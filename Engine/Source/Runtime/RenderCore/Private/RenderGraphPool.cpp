#include "RenderCore/RenderGraphPool.h"

#include "Core/Assert.h"
#include "Core/Platform/PlatformTime.h"
#include "RenderCore/RenderCoreLog.h"

#include <algorithm>
#include <utility>

namespace
{
bool IsSameDesc(const PTextureDesc& Left, const PTextureDesc& Right)
{
    return Left.Width == Right.Width && Left.Height == Right.Height && Left.MipCount == Right.MipCount &&
           Left.Format == Right.Format && Left.Usage == Right.Usage && Left.ClearColor == Right.ClearColor &&
           Left.ClearDepth == Right.ClearDepth;
}
}

PRenderGraphPool::PRenderGraphPool(PDevice& InDevice, PShaderLibrary& ShaderLibrary, PPipelineCache& InPipelineCache)
    : Device(InDevice),
      PipelineCache(InPipelineCache)
{
    PShaderDesc Desc;
    Desc.VirtualPath = "/Engine/Shaders/Public/Fullscreen.hlsl";
    Desc.EntryPoint = "FullscreenVertexMain";
    Desc.Stage = PShaderStage::Vertex;
    FullscreenVertexShader = ShaderLibrary.Load(Desc);

    Desc.VirtualPath = "/Engine/Shaders/Private/DebugView.hlsl";
    Desc.EntryPoint = "PixelMain";
    Desc.Stage = PShaderStage::Pixel;
    DebugViewShader = ShaderLibrary.Load(Desc);
}

PRenderGraphPool::~PRenderGraphPool()
{
    for (const PPooledTexture& Pooled : Textures)
    {
        Device.DestroyTexture(Pooled.Texture);
    }
    if (DebugViewTexture.IsValid())
    {
        Device.DestroyTexture(DebugViewTexture);
    }
    for (const PMemoryHeapHandle Heap : Heaps)
    {
        Device.DestroyMemoryHeap(Heap);
    }
}

void PRenderGraphPool::EndFrame()
{
    for (int32 Index = Textures.Num() - 1; Index >= 0; --Index)
    {
        PPooledTexture& Pooled = Textures[Index];
        if (Pooled.bAcquired)
        {
            // The graph kept it for the next frame.
            continue;
        }
        ++Pooled.UnusedFrameCount;
        if (Pooled.UnusedFrameCount > UnusedFrameLimit)
        {
            Device.DestroyTexture(Pooled.Texture);
            Textures.RemoveAt(Index);
        }
    }
    for (int32 Index = Heaps.Num() - 1; Index >= 0; --Index)
    {
        bool bUsed = false;
        for (const PPooledTexture& Pooled : Textures)
        {
            bUsed |= Pooled.Heap == Heaps[Index];
        }
        if (!bUsed)
        {
            Device.DestroyMemoryHeap(Heaps[Index]);
            Heaps.RemoveAt(Index);
        }
    }
    PeakBytes = std::exchange(FramePeakBytes, UsedBytes);

    if (DebugView.PassName.IsNone() && DebugViewTexture.IsValid())
    {
        Device.DestroyTexture(DebugViewTexture);
        DebugViewTexture = {};
    }
}

void PRenderGraphPool::SetPassEnabled(PName PassName, bool bEnabled)
{
    for (int32 Index = 0; Index < DisabledPasses.Num(); ++Index)
    {
        if (DisabledPasses[Index] == PassName)
        {
            if (bEnabled)
            {
                DisabledPasses.RemoveAt(Index);
            }
            return;
        }
    }
    if (!bEnabled)
    {
        DisabledPasses.Add(PassName);
    }
}

bool PRenderGraphPool::IsPassEnabled(PName PassName) const
{
    return !DisabledPasses.Contains(PassName);
}

int32 PRenderGraphPool::GetTextureCount() const
{
    return Textures.Num();
}

int32 PRenderGraphPool::GetHeapCount() const
{
    return Heaps.Num();
}

uint64 PRenderGraphPool::GetHeapBytes() const
{
    uint64 Bytes = 0;
    for (const PMemoryHeapHandle Heap : Heaps)
    {
        Bytes += Device.GetMemoryHeap(Heap).GetSize();
    }
    return Bytes;
}

uint64 PRenderGraphPool::GetPeakBytes() const
{
    return PeakBytes;
}

const PArray<PRenderGraphPassInfo>& PRenderGraphPool::GetPasses() const
{
    return Passes;
}

const PArray<PPassFrameTime>& PRenderGraphPool::GetGpuFrameTimes() const
{
    return GpuFrameTimes;
}

void PRenderGraphPool::SetDebugView(const PDebugViewDesc& Desc)
{
    DebugView = Desc;
}

const PDebugViewDesc& PRenderGraphPool::GetDebugView() const
{
    return DebugView;
}

const PDebugViewInfo& PRenderGraphPool::GetDebugViewInfo() const
{
    return DebugViewInfo;
}

PTextureHandle PRenderGraphPool::GetDebugViewTexture() const
{
    return DebugViewTexture;
}

bool PRenderGraphPool::FindOffset(PMemoryHeapHandle Heap, const PTextureMemory& Memory, uint64& Offset) const
{
    // Each move passes one of the acquired textures, so the loop ends.
    Offset = 0;
    bool bMoved = true;
    while (bMoved)
    {
        bMoved = false;
        for (const PPooledTexture& Pooled : Textures)
        {
            const uint64 End = Pooled.Offset + Pooled.Memory.Size;
            if (Pooled.bAcquired && Pooled.Heap == Heap && Pooled.Offset < Offset + Memory.Size && Offset < End)
            {
                Offset = (End + Memory.Alignment - 1) / Memory.Alignment * Memory.Alignment;
                bMoved = true;
            }
        }
    }
    return Offset + Memory.Size <= Device.GetMemoryHeap(Heap).GetSize();
}

PTextureHandle PRenderGraphPool::AcquireTexture(const PTextureDesc& Desc, PName Name)
{
    PTextureMemory Memory;
    for (const PPooledTexture& Pooled : Textures)
    {
        if (IsSameDesc(Device.GetTexture(Pooled.Texture).GetDesc(), Desc))
        {
            Memory = Pooled.Memory;
            break;
        }
    }
    if (Memory.Size == 0)
    {
        Memory = Device.GetTextureMemory(Desc);
    }

    PMemoryHeapHandle Heap;
    uint64 Offset = 0;
    for (const PMemoryHeapHandle Other : Heaps)
    {
        if (FindOffset(Other, Memory, Offset))
        {
            Heap = Other;
            break;
        }
    }
    if (!Heap.IsValid())
    {
        Heap = Device.CreateMemoryHeap(std::max(HeapSize, Memory.Size), "Render Graph Heap");
        Heaps.Add(Heap);
        Offset = 0;
    }
    UsedBytes += Memory.Size;
    FramePeakBytes = std::max(FramePeakBytes, UsedBytes);

    for (PPooledTexture& Pooled : Textures)
    {
        if (Pooled.Heap == Heap && Pooled.Offset == Offset &&
            IsSameDesc(Device.GetTexture(Pooled.Texture).GetDesc(), Desc))
        {
            Pooled.UnusedFrameCount = 0;
            Pooled.bAcquired = true;
            Device.RenameTexture(Pooled.Texture, Name.ToString());
            return Pooled.Texture;
        }
    }

    PPooledTexture& Added = Textures.Emplace();
    Added.Texture = Device.CreatePlacedTexture(Desc, Heap, Offset, Name.ToString());
    Added.Heap = Heap;
    Added.Offset = Offset;
    Added.Memory = Memory;
    Added.bAcquired = true;
    return Added.Texture;
}

void PRenderGraphPool::ReleaseTexture(PTextureHandle Texture)
{
    for (PPooledTexture& Pooled : Textures)
    {
        if (Pooled.Texture == Texture)
        {
            PE_ASSERT(Pooled.bAcquired);
            PE_ASSERT(Device.GetTexture(Texture).GetState() == PTextureState::Inactive);
            Pooled.bAcquired = false;
            UsedBytes -= Pooled.Memory.Size;
            return;
        }
    }
    PE_ASSERT(false);
}

PTextureHandle PRenderGraphPool::PrepareDebugViewTexture(int32 Width, int32 Height)
{
    if (DebugViewTexture.IsValid())
    {
        const PTextureDesc& Desc = Device.GetTexture(DebugViewTexture).GetDesc();
        if (Desc.Width == Width && Desc.Height == Height)
        {
            return DebugViewTexture;
        }
        Device.DestroyTexture(DebugViewTexture);
    }

    PTextureDesc Desc;
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.Format = PPixelFormat::R8G8B8A8Unorm;
    Desc.Usage = PTextureUsage::RenderTarget | PTextureUsage::ShaderResource;
    DebugViewTexture = Device.CreateTexture(Desc, DebugViewName.ToString());
    return DebugViewTexture;
}

bool PRenderGraphPool::MarkReported(PName PassName, PName TextureName)
{
    const PReportedError Reported = {PassName, TextureName};
    if (ReportedErrors.Contains(Reported))
    {
        return false;
    }
    ReportedErrors.Add(Reported);
    return true;
}

void PRenderGraphPool::ForgetReportedErrors()
{
    ReportedErrors.Clear();
}

void PRenderGraphPool::UpdateGpuTimes()
{
    PArray<PPassTimestamps>& Finished = Timestamps[Device.GetFrameIndex()];
    for (const PPassTimestamps& Pass : Finished)
    {
        // The frame may have no timestamps, if the last graph did not run in the one PDevice::FrameCount frames ago.
        if (Pass.EndIndex >= Device.GetTimestampCount())
        {
            break;
        }

        PPassGpuTime* Time = nullptr;
        for (PPassGpuTime& Other : GpuTimes)
        {
            if (Other.PassName == Pass.PassName)
            {
                Time = &Other;
                break;
            }
        }
        if (!Time)
        {
            Time = &GpuTimes.Emplace();
            Time->PassName = Pass.PassName;
        }
        const double Seconds = Device.GetTimestampSeconds(Pass.EndIndex) - Device.GetTimestampSeconds(Pass.BeginIndex);
        Time->FrameSeconds = std::max(Time->FrameSeconds, 0.0) + Seconds;
    }
    Finished.Clear();

    GpuFrameTimes.Clear();
    for (PPassGpuTime& Time : GpuTimes)
    {
        if (Time.FrameSeconds >= 0.0)
        {
            GpuFrameTimes.Add({Time.PassName, Time.FrameSeconds});
            Time.Seconds += Time.FrameSeconds;
            ++Time.FrameCount;
            Time.FrameSeconds = -1.0;
        }
    }

    const double Now = PPlatformTime::GetSeconds();
    if (Now - GpuTimeStart < GpuTimePeriod)
    {
        return;
    }
    GpuTimeStart = Now;
    for (int32 Index = GpuTimes.Num() - 1; Index >= 0; --Index)
    {
        PPassGpuTime& Time = GpuTimes[Index];
        if (Time.FrameCount == 0)
        {
            GpuTimes.RemoveAt(Index);
            continue;
        }
        Time.Milliseconds = static_cast<float>(Time.Seconds * 1000.0 / Time.FrameCount);
        Time.Seconds = 0.0;
        Time.FrameCount = 0;
    }
}

void PRenderGraphPool::AddTimestamps(PName PassName, int32 BeginIndex, int32 EndIndex)
{
    if (BeginIndex != IndexNone && EndIndex != IndexNone)
    {
        Timestamps[Device.GetFrameIndex()].Add({PassName, BeginIndex, EndIndex});
    }
    else if (!bTimestampLimitReported)
    {
        bTimestampLimitReported = true;
        PE_LOG(
            LogRenderGraph,
            Warning,
            "Some passes have no GPU time, because a frame has at most {} timestamps",
            PDevice::MaxTimestampCount);
    }
}

float PRenderGraphPool::GetGpuMilliseconds(PName PassName) const
{
    for (const PPassGpuTime& Time : GpuTimes)
    {
        if (Time.PassName == PassName)
        {
            return Time.Milliseconds;
        }
    }
    return -1.0f;
}
