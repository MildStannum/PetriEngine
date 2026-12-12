#include "Launch/Engine.h"

#include "Core/Assert.h"
#include "Core/Async/JobQueue.h"
#include "Core/Misc/Paths.h"
#include "Core/Misc/Settings.h"
#include "Core/Platform/PlatformTime.h"
#include "Core/Platform/Window.h"
#include "DebugUi.h"
#include "Gui/Gui.h"
#include "Launch/Application.h"
#include "Launch/LaunchLog.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/RenderGraphPool.h"
#include "RenderCore/ShaderCompiler.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderWatcher.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "RHI/RenderDoc.h"
#include "RHI/SwapChain.h"
#include "SettingKeys.h"

#include <algorithm>

namespace
{
bool bEngineCreated = false;
}

PEngine::PEngine(const PEngineDesc& Desc)
{
    PE_ASSERT(!bEngineCreated);
    bEngineCreated = true;

    PPaths::SetProjectDir(Desc.ProjectDir);
    const PResult<void> LogFile = PLog::OpenFile(PPaths::GetLogDir() / PPath(PPaths::GetProjectName() + ".log"));
    if (!LogFile.IsOk())
    {
        PE_LOG(LogLaunch, Warning, "{}", LogFile.GetError());
    }
    PE_LOG(LogLaunch, Info, "Engine: {}", PPaths::GetEngineDir());
    PE_LOG(LogLaunch, Info, "Project: {}", PPaths::GetProjectDir());

    const bool bVSync = PSettings::GetBool(PSettingKeys::VSync, true);
    const bool bGpuBasedValidation = PSettings::GetBool(PSettingKeys::GpuBasedValidation, false);
    const bool bLoadRenderDoc = PSettings::GetBool(PSettingKeys::LoadRenderDoc, false);

    PRenderDoc::Initialize(bLoadRenderDoc, PPaths::GetCaptureDir());

    PWindowDesc WindowDesc;
    WindowDesc.Title = Desc.WindowTitle;
    WindowDesc.Width = Desc.WindowWidth;
    WindowDesc.Height = Desc.WindowHeight;
    Window = PUniquePtr<PWindow>::Make(WindowDesc);

    PDeviceDesc DeviceDesc;
    DeviceDesc.bEnableGpuBasedValidation = bGpuBasedValidation;
    Device = PUniquePtr<PDevice>::Make(DeviceDesc);

    PSwapChainDesc SwapChainDesc;
    SwapChainDesc.WindowHandle = Window->GetNativeHandle();
    SwapChainDesc.Width = Window->GetWidth();
    SwapChainDesc.Height = Window->GetHeight();
    SwapChainDesc.bVSync = bVSync;
    SwapChain = PUniquePtr<PSwapChain>::Make(*Device, SwapChainDesc);

    Gui = PUniquePtr<PGui>::Make(*Window, *Device);
    ShaderCompiler = PUniquePtr<PShaderCompiler>::Make();
    JobQueue = PUniquePtr<PJobQueue>::Make();
    PE_LOG(LogLaunch, Info, "Job threads: {}", JobQueue->GetThreadCount());
    ShaderLibrary = PUniquePtr<PShaderLibrary>::Make(*ShaderCompiler, *JobQueue);
    ShaderLibrary->SetAutoApply(PSettings::GetBool(PSettingKeys::AutoApplyShaders, true));
    PipelineCache = PUniquePtr<PPipelineCache>::Make(*Device, *ShaderLibrary);
    RenderGraphPool = PUniquePtr<PRenderGraphPool>::Make(*Device, *ShaderLibrary, *PipelineCache);
    ShaderWatcher = PUniquePtr<PShaderWatcher>::Make(*ShaderLibrary);
    DebugUi = PUniquePtr<PDebugUi>::Make(bVSync, bGpuBasedValidation, bLoadRenderDoc);
}

PEngine::~PEngine()
{
    DebugUi.Reset();
    ShaderWatcher.Reset();
    RenderGraphPool.Reset();
    PipelineCache.Reset();
    ShaderLibrary.Reset();
    JobQueue.Reset();
    ShaderCompiler.Reset();
    Gui.Reset();
    SwapChain.Reset();
    PE_LOG(LogLaunch, Info, "Debug layer messages: {}", Device->GetDebugMessageCount());
    Device.Reset();
    Window.Reset();
}

int32 PEngine::Run(PApplication& Application)
{
    const PResult<void> Initialized = Application.Initialize(*this);
    if (Initialized.IsOk())
    {
        RunFrames(Application);
    }
    else
    {
        PE_LOG(LogLaunch, Error, "Failed to initialize the application: {}", Initialized.GetError());
    }
    Application.Shutdown(*this);
    return Initialized.IsOk() ? 0 : 1;
}

PWindow& PEngine::GetWindow()
{
    return *Window;
}

PDevice& PEngine::GetDevice()
{
    return *Device;
}

PSwapChain& PEngine::GetSwapChain()
{
    return *SwapChain;
}

const PShaderCompiler& PEngine::GetShaderCompiler() const
{
    return *ShaderCompiler;
}

PJobQueue& PEngine::GetJobQueue()
{
    return *JobQueue;
}

PShaderLibrary& PEngine::GetShaderLibrary()
{
    return *ShaderLibrary;
}

PPipelineCache& PEngine::GetPipelineCache()
{
    return *PipelineCache;
}

const PRenderGraphPool& PEngine::GetRenderGraphPool() const
{
    return *RenderGraphPool;
}

void PEngine::RunFrames(PApplication& Application)
{
    double LastSeconds = 0.0;
    bool bFirstFrame = true;

    while (true)
    {
        Window->PumpMessages();
        if (!Window->IsOpen())
        {
            break;
        }
        if (Window->IsMinimized())
        {
            Window->WaitForMessage();
            LastSeconds = PPlatformTime::GetSeconds();
            continue;
        }

        if (SwapChain->Resize(Window->GetWidth(), Window->GetHeight()))
        {
            Application.OnResize(*this, SwapChain->GetWidth(), SwapChain->GetHeight());
        }

        const double Seconds = PPlatformTime::GetSeconds();
        const double DeltaSeconds = bFirstFrame ? 0.0 : Seconds - LastSeconds;
        LastSeconds = Seconds;
        bFirstFrame = false;

        ShaderWatcher->Tick();
        ShaderLibrary->Tick();
        Gui->BeginFrame();
        DebugUi->Draw(*this, DeltaSeconds);
        Application.Update(*this, std::min(static_cast<float>(DeltaSeconds), MaxDeltaSeconds));
        DebugUi->DrawShaderErrors(*this);

        RenderFrame(Application);
        SwapChain->Present();
        PRenderDoc::Tick();
    }
}

void PEngine::RenderFrame(PApplication& Application)
{
    PCommandList& List = Device->BeginFrame();
    const PTextureHandle BackBuffer = SwapChain->GetCurrentBackBuffer();
    List.Transition(BackBuffer, PTextureState::RenderTarget);
    List.ClearRenderTarget(BackBuffer, {0.0f, 0.0f, 0.0f, 1.0f});

    PRenderGraph Graph(*RenderGraphPool);
    Graph.ImportTexture(PFrameResource::BackBuffer, BackBuffer);
    Application.BuildRenderGraph(*this, Graph);
    Graph.Execute(List);
    RenderGraphPool->EndFrame();

    List.Transition(BackBuffer, PTextureState::RenderTarget);
    Gui->Render(List, BackBuffer);
    List.Transition(BackBuffer, PTextureState::Common);
    Device->EndFrame();
}
