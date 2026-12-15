#include "BenchmarkRun.h"

#include "Core/Assert.h"
#include "Core/Misc/CpuTimes.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/PlatformTime.h"
#include "Launch/Engine.h"
#include "Launch/LaunchLog.h"
#include "RenderCore/RenderGraphPool.h"
#include "RenderCore/ShaderLibrary.h"
#include "Renderer/Renderer.h"
#include "RHI/Device.h"
#include "RHI/SwapChain.h"
#include "Scene/Scene.h"

#include <utility>

namespace
{
constexpr double MillisecondsPerSecond = 1000.0;

// Of sorted values.
double GetMedian(const PArray<double>& Values)
{
    const int32 Middle = Values.Num() / 2;
    return Values.Num() % 2 == 1 ? Values[Middle] : (Values[Middle - 1] + Values[Middle]) * 0.5;
}

PJsonValue MakeSize(int32 Width, int32 Height)
{
    PJsonValue Size = PJsonValue::MakeArray();
    Size.Add(Width);
    Size.Add(Height);
    return Size;
}
}

PBenchmarkRun::PBenchmarkRun(const PBenchmarkDesc& InDesc) : Desc(InDesc)
{
    PE_ASSERT(Desc.MeasuredFrames > 0);
    FrameSeconds.Reserve(Desc.MeasuredFrames);
}

void PBenchmarkRun::AddFrame(PEngine& Engine, double Seconds)
{
    if (StartupSeconds == 0.0)
    {
        StartupSeconds = PPlatformTime::GetSecondsSinceProcessStart();
    }
    if (IsFinished() || !UpdateWarmup(Engine, Seconds))
    {
        return;
    }
    FrameSeconds.Add(Seconds);
    for (const PCpuFrameTime& Time : PCpuTimes::GetFrameTimes())
    {
        AddTime(CpuTimes, Time.Name, Time.Seconds, Time.Count);
    }
    for (const PPassFrameTime& Time : Engine.GetRenderGraphPool().GetGpuFrameTimes())
    {
        AddTime(GpuTimes, Time.PassName, Time.Seconds, 1);
    }
}

bool PBenchmarkRun::IsFinished() const
{
    return FrameSeconds.Num() >= Desc.MeasuredFrames;
}

PResult<void> PBenchmarkRun::Save(PEngine& Engine) const
{
    PArray<double> SortedSeconds = FrameSeconds;
    SortedSeconds.Sort();
    const double FrameCount = FrameSeconds.Num();

    PJsonValue Cpu = PJsonValue::MakeObject();
    for (const PTotalTime& Time : CpuTimes)
    {
        PJsonValue Value = PJsonValue::MakeObject();
        Value.Set("Milliseconds", Time.Seconds * MillisecondsPerSecond / FrameCount);
        Value.Set("CountPerFrame", Time.Count / FrameCount);
        Cpu.Set(Time.Name.ToString(), std::move(Value));
    }
    PJsonValue Gpu = PJsonValue::MakeObject();
    double GpuSeconds = 0.0;
    for (const PTotalTime& Time : GpuTimes)
    {
        Gpu.Set(Time.Name.ToString(), Time.Seconds * MillisecondsPerSecond / FrameCount);
        GpuSeconds += Time.Seconds;
    }

    const PSwapChain& SwapChain = Engine.GetSwapChain();
    const PViewConstants& View = Engine.GetViewConstants();
    const PRenderer& Renderer = Engine.GetRenderer();
    PJsonValue Counts = PJsonValue::MakeObject();
    Counts.Set("Entities", Engine.GetScene().GetEntityCount());
    Counts.Set("Objects", Renderer.GetObjectCount());
    Counts.Set("Draws", Renderer.GetDrawCount());
    Counts.Set("CulledObjects", Renderer.GetCulledObjectCount());
    Counts.Set("Lights", Renderer.GetLightCount());
    Counts.Set("SkinnedObjects", Renderer.GetSkinnedObjectCount());
    Counts.Set("MorphedObjects", Renderer.GetMorphedObjectCount());
    Counts.Set("RenderGraphPeakBytes", static_cast<int64>(Engine.GetRenderGraphPool().GetPeakBytes()));

    PJsonValue Root = PJsonValue::MakeObject();
    Root.Set("Name", PStringView(Desc.Name));
    Root.Set("Configuration", PE_BUILD_DEBUG ? "Debug" : "Release");
    Root.Set("Editor", Engine.GetViewportTexture().IsValid());
    Root.Set("Gpu", PStringView(Engine.GetDevice().GetAdapterName()));
    Root.Set("WindowSize", MakeSize(SwapChain.GetWidth(), SwapChain.GetHeight()));
    Root.Set("SceneSize", MakeSize(static_cast<int32>(View.ViewSize.X), static_cast<int32>(View.ViewSize.Y)));
    Root.Set("MeasuredFrames", FrameSeconds.Num());
    Root.Set("Details", Desc.Details);
    Root.Set("StartupMilliseconds", StartupSeconds * MillisecondsPerSecond);
    Root.Set("FrameMilliseconds", MakeFrameJson(SortedSeconds));
    Root.Set("CpuMilliseconds", std::move(Cpu));
    Root.Set("GpuMilliseconds", std::move(Gpu));
    Root.Set("GpuTotalMilliseconds", GpuSeconds * MillisecondsPerSecond / FrameCount);
    Root.Set("GpuMemoryBytes", static_cast<int64>(Engine.GetDevice().GetUsedVideoMemory()));
    Root.Set("Counts", std::move(Counts));

    const PPath Directory = Desc.OutputFile.GetParent();
    if (!Directory.IsEmpty())
    {
        const PResult<void> Created = PFileSystem::CreateDirectories(Directory);
        if (!Created.IsOk())
        {
            return Created;
        }
    }
    const PResult<void> Saved = PJson::Save(Desc.OutputFile, Root);
    if (!Saved.IsOk())
    {
        return Saved;
    }
    PE_LOG(
        LogLaunch,
        Info,
        "Benchmark {}: median {:.4f} ms of {} frames, {}",
        Desc.Name,
        GetMedian(SortedSeconds) * MillisecondsPerSecond,
        FrameSeconds.Num(),
        Desc.OutputFile);
    return {};
}

void PBenchmarkRun::AddTime(PArray<PTotalTime>& Times, PName Name, double Seconds, int32 Count)
{
    for (PTotalTime& Time : Times)
    {
        if (Time.Name == Name)
        {
            Time.Seconds += Seconds;
            Time.Count += Count;
            return;
        }
    }
    Times.Add({Name, Seconds, Count});
}

bool PBenchmarkRun::UpdateWarmup(PEngine& Engine, double Seconds)
{
    if (WarmupFrameCount >= Desc.WarmupFrames && WarmupSeconds >= Desc.WarmupSeconds)
    {
        return true;
    }
    if (Engine.GetShaderLibrary().GetCompilingCount() > 0 || Engine.GetPipelineCache().GetCreatingCount() > 0)
    {
        WarmupFrameCount = 0;
        WarmupSeconds = 0.0;
        return false;
    }
    ++WarmupFrameCount;
    WarmupSeconds += Seconds;
    return false;
}

PJsonValue PBenchmarkRun::MakeFrameJson(const PArray<double>& SortedSeconds) const
{
    double Sum = 0.0;
    for (const double Seconds : SortedSeconds)
    {
        Sum += Seconds;
    }
    PJsonValue Json = PJsonValue::MakeObject();
    Json.Set("Average", Sum * MillisecondsPerSecond / SortedSeconds.Num());
    Json.Set("Median", GetMedian(SortedSeconds) * MillisecondsPerSecond);
    Json.Set("Min", SortedSeconds[0] * MillisecondsPerSecond);
    Json.Set("Max", SortedSeconds.Last() * MillisecondsPerSecond);
    return Json;
}
