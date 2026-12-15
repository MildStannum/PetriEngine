#include "Launch/Engine.h"

#include "Animation/AnimationSystem.h"
#include "Asset/AssetImportManager.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/AssetWatcher.h"
#include "Asset/EngineAssets.h"
#include "Asset/GltfImporter.h"
#include "Asset/MaterialImporter.h"
#include "Asset/TextureImporter.h"
#include "BenchmarkRun.h"
#include "Core/Assert.h"
#include "Core/Async/JobQueue.h"
#include "Core/Math/Math.h"
#include "Core/Misc/CpuTimes.h"
#include "Core/Misc/Paths.h"
#include "Core/Misc/Settings.h"
#include "Core/Platform/Input.h"
#include "Core/Platform/PlatformTime.h"
#include "Core/Platform/Window.h"
#include "DebugUi.h"
#include "Gui/Gui.h"
#include "Launch/Application.h"
#include "Launch/Benchmark.h"
#include "Launch/FrameNames.h"
#include "Launch/LaunchLog.h"
#include "RenderCore/FrameConstants.h"
#include "RenderCore/PassFiles.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/RenderGraphPool.h"
#include "RenderCore/ShaderCompiler.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderParameters.h"
#include "RenderCore/ShaderWatcher.h"
#include "Renderer/Renderer.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "RHI/RenderDoc.h"
#include "RHI/SwapChain.h"
#include "Scene/Camera.h"
#include "Scene/Scene.h"
#include "Scene/SceneComponents.h"
#include "Scene/SceneFile.h"
#include "SettingKeys.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace
{
bool bEngineCreated = false;

// A whole frame, for PCpuTimes.
constexpr const char* FrameScopeName = "Frame";

struct POutputConstants
{
    uint32 SourceIndex;
};

// Makes the transient descendants of the entity roots.
void DetachTransient(PScene& Scene, PEntityHandle Entity)
{
    const PArray<PEntityHandle> Children = Scene.GetChildren(Entity);
    for (const PEntityHandle Child : Children)
    {
        if (Scene.IsTransient(Child))
        {
            Scene.SetParent(Child, PEntityHandle());
        }
        else
        {
            DetachTransient(Scene, Child);
        }
    }
}

// Returns the address for the GPU, which is valid in this frame.
template <typename ConstantsType>
uint64 UploadConstants(PDevice& Device, const ConstantsType& Constants)
{
    const PUploadAllocation Upload = Device.AllocateUpload(sizeof(Constants), PDevice::ConstantBufferAlignment);
    std::memcpy(Upload.Data, &Constants, sizeof(Constants));
    return Upload.GpuAddress;
}
}

PEngine::PEngine(const PEngineDesc& Desc)
{
    PE_ASSERT(!bEngineCreated);
    bEngineCreated = true;
    PCpuTimes::SetThread();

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

    PRenderDoc::Initialize(bLoadRenderDoc && !Desc.bBenchmark, PPaths::GetCaptureDir());

    PWindowDesc WindowDesc;
    WindowDesc.Title = Desc.WindowTitle;
    WindowDesc.Width = Desc.WindowWidth;
    WindowDesc.Height = Desc.WindowHeight;
    WindowDesc.bOffScreen = Desc.bBenchmark;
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
    ShaderParameters = PUniquePtr<PShaderParameters>::Make(*Device, *ShaderLibrary);
    PipelineCache = PUniquePtr<PPipelineCache>::Make(*Device, *ShaderLibrary, *JobQueue);
    ShaderLibrary->SetApplyCondition(
        [this]()
        {
            return PipelineCache->PrepareNext();
        });
    RenderExtensions = PUniquePtr<PRenderExtensions>::Make();
    PassFiles = PUniquePtr<PPassFiles>::Make(*ShaderLibrary, *ShaderParameters, *RenderExtensions);
    RenderGraphPool = PUniquePtr<PRenderGraphPool>::Make(*Device, *ShaderLibrary, *PipelineCache);
    ShaderWatcher = PUniquePtr<PShaderWatcher>::Make(*ShaderLibrary);
    DebugUi = PUniquePtr<PDebugUi>::Make(bVSync, bGpuBasedValidation, bLoadRenderDoc);

    PShaderDesc OutputDesc;
    OutputDesc.VirtualPath = "/Engine/Shaders/Private/Output.hlsl";
    OutputDesc.EntryPoint = "PixelMain";
    OutputDesc.Stage = PShaderStage::Pixel;
    OutputShader = ShaderLibrary->Load(OutputDesc);

    AssetImportManager = PUniquePtr<PAssetImportManager>::Make(PPaths::GetAssetCacheDir());
    AssetImportManager->RegisterImporter(PUniquePtr<PGltfImporter>::Make());
    AssetImportManager->RegisterImporter(PUniquePtr<PMaterialImporter>::Make());
    AssetImportManager->RegisterImporter(PUniquePtr<PTextureImporter>::Make(*JobQueue));
    if (Desc.bImportBeforeStart)
    {
        AssetImportManager->ImportDirectory(PPaths::GetEngineContentDir());
        AssetImportManager->ImportDirectory(PPaths::GetProjectContentDir());
    }
    AssetRegistry = PUniquePtr<PAssetRegistry>::Make();
    AssetRegistry->ScanDirectory(PPaths::GetEngineContentDir());
    AssetRegistry->ScanDirectory(PPaths::GetProjectContentDir());
    AssetManager = PUniquePtr<PAssetManager>::Make(*Device, *AssetRegistry, *AssetImportManager);
    PEngineAssets::Create(*AssetManager);
    const PArray<PPath> ContentDirectories = {PPaths::GetEngineContentDir(), PPaths::GetProjectContentDir()};
    AssetWatcher = PUniquePtr<PAssetWatcher>::Make(
        *JobQueue, *AssetImportManager, *AssetRegistry, *AssetManager, ContentDirectories, Desc.bImportBeforeStart);
    Renderer = PUniquePtr<PRenderer>::Make(*Device, *ShaderLibrary, *PipelineCache, *AssetManager);
    ShaderParameters->SetDefaultTextures(Renderer->GetDefaultTextures(), PShaderParameters::DefaultTextureCount);

    PSceneComponents::Register();
    Scene = PUniquePtr<PScene>::Make();
    AnimationSystem = PUniquePtr<PAnimationSystem>::Make();
}

PEngine::~PEngine()
{
    SetViewportSize(0, 0);
    AnimationSystem.Reset();
    Scene.Reset();
    Renderer.Reset();
    AssetWatcher.Reset();
    AssetManager.Reset();
    AssetRegistry.Reset();
    AssetImportManager.Reset();
    DebugUi.Reset();
    ShaderWatcher.Reset();
    RenderGraphPool.Reset();
    PassFiles.Reset();
    RenderExtensions.Reset();
    PipelineCache.Reset();
    ShaderParameters.Reset();
    ShaderLibrary.Reset();
    JobQueue.Reset();
    ShaderCompiler.Reset();
    Gui.Reset();
    SwapChain.Reset();
    PE_LOG(LogLaunch, Info, "Debug layer messages: {}", Device->GetDebugMessageCount());
    Device.Reset();
    Window.Reset();
}

int32 PEngine::Run(PApplication& InApplication)
{
    Application = &InApplication;
    const PResult<void> Initialized = Application->Initialize(*this);
    if (Initialized.IsOk())
    {
        RunFrames();
    }
    else
    {
        PE_LOG(LogLaunch, Error, "Failed to initialize the application: {}", Initialized.GetError());
    }
    AssetWatcher->Stop();
    Application->Shutdown(*this);
    Application = nullptr;
    if (Benchmark)
    {
        PE_LOG(LogLaunch, Error, "The benchmark did not finish");
    }
    return Initialized.IsOk() && !Benchmark ? 0 : 1;
}

void PEngine::RequestExit()
{
    bExitRequested = true;
}

PResult<void> PEngine::StartBenchmark(const PBenchmarkDesc& Desc)
{
    if (Device->IsGpuBasedValidationEnabled())
    {
        return PError{"A benchmark cannot run with GPU-based validation"};
    }
    if (PRenderDoc::IsAvailable())
    {
        return PError{"A benchmark cannot run with RenderDoc"};
    }
    SwapChain->SetVSync(false);
    Gui->DisableLayoutFile();
    Benchmark = PUniquePtr<PBenchmarkRun>::Make(Desc);
    return {};
}

bool PEngine::IsPlaying() const
{
    return bPlaying;
}

void PEngine::SetPlaying(bool bInPlaying)
{
    bPlaying = bInPlaying;
    bPlayPaused = false;
}

void PEngine::SetPlayPaused(bool bPaused)
{
    bPlayPaused = bPlaying && bPaused;
}

bool PEngine::IsPlayPaused() const
{
    return bPlayPaused;
}

PWindow& PEngine::GetWindow()
{
    return *Window;
}

PDevice& PEngine::GetDevice()
{
    return *Device;
}

const PInput& PEngine::GetInput() const
{
    return Window->GetInput();
}

void PEngine::SetMouseCaptured(bool bCaptured)
{
    Window->SetMouseCaptured(bCaptured);
    Gui->SetInputEnabled(!bCaptured);
    bGuiInputDisabled = bCaptured;
}

bool PEngine::IsMouseCaptured() const
{
    return Window->IsMouseCaptured();
}

void PEngine::SetViewportSize(int32 Width, int32 Height)
{
    PE_ASSERT((Width > 0 && Height > 0) || (Width == 0 && Height == 0));
    if (ViewportTexture.IsValid())
    {
        const PTextureDesc& Current = Device->GetTexture(ViewportTexture).GetDesc();
        if (Current.Width == Width && Current.Height == Height)
        {
            return;
        }
        Device->DestroyTexture(ViewportTexture);
        ViewportTexture = {};
    }
    if (Width == 0)
    {
        return;
    }

    // Passes write to it as to the back buffer: linear values, which the format converts.
    PTextureDesc Desc;
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.Format = PPixelFormat::R8G8B8A8UnormSrgb;
    Desc.Usage = PTextureUsage::RenderTarget | PTextureUsage::ShaderResource;
    Desc.bReadStoredValues = true;
    ViewportTexture = Device->CreateTexture(Desc, "Viewport");
}

PTextureHandle PEngine::GetViewportTexture() const
{
    return ViewportTexture;
}

void PEngine::SetViewportHovered(bool bHovered)
{
    bViewportHovered = bHovered;
}

bool PEngine::IsViewHovered() const
{
    return ViewportTexture.IsValid() ? bViewportHovered : !Gui->WantsMouse();
}

PSwapChain& PEngine::GetSwapChain()
{
    return *SwapChain;
}

PGui& PEngine::GetGui()
{
    return *Gui;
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

PShaderParameters& PEngine::GetShaderParameters()
{
    return *ShaderParameters;
}

PPipelineCache& PEngine::GetPipelineCache()
{
    return *PipelineCache;
}

PRenderExtensions& PEngine::GetRenderExtensions()
{
    return *RenderExtensions;
}

PRenderGraphPool& PEngine::GetRenderGraphPool()
{
    return *RenderGraphPool;
}

const PPassFiles& PEngine::GetPassFiles() const
{
    return *PassFiles;
}

PAssetRegistry& PEngine::GetAssetRegistry()
{
    return *AssetRegistry;
}

PAssetImportManager& PEngine::GetAssetImportManager()
{
    return *AssetImportManager;
}

PAssetManager& PEngine::GetAssetManager()
{
    return *AssetManager;
}

const PAssetWatcher& PEngine::GetAssetWatcher() const
{
    return *AssetWatcher;
}

PRenderer& PEngine::GetRenderer()
{
    return *Renderer;
}

const PRenderer& PEngine::GetRenderer() const
{
    return *Renderer;
}

PScene& PEngine::GetScene()
{
    return *Scene;
}

const PAnimationSystem& PEngine::GetAnimationSystem() const
{
    return *AnimationSystem;
}

PResult<void> PEngine::LoadScene(const PPath& File)
{
    PE_ASSERT(!bRenderingFrame);
    const PArray<PEntityHandle> OldRoots = Scene->GetRootEntities();
    const PResult<PArray<PEntityHandle>> NewRoots = PSceneFile::Load(*Scene, *AssetRegistry, File);
    if (!NewRoots.IsOk())
    {
        return PError{NewRoots.GetError()};
    }
    DestroyEntities(OldRoots);
    FinishSceneChange(File);
    PE_LOG(LogLaunch, Info, "Loaded {}", File);
    return {};
}

PResult<void> PEngine::SaveScene(const PPath& File)
{
    const PResult<void> Saved = PSceneFile::Save(*Scene, *AssetRegistry, Scene->GetRootEntities(), File);
    if (!Saved.IsOk())
    {
        return Saved;
    }
    SceneFile = File;
    bSceneModified = false;
    PE_LOG(LogLaunch, Info, "Saved {}", File);
    return {};
}

void PEngine::NewScene()
{
    PE_ASSERT(!bRenderingFrame);
    DestroyEntities(PArray<PEntityHandle>(Scene->GetRootEntities()));
    FinishSceneChange(PPath());
}

void PEngine::RestoreScene(const PScene& Copy, const PPath& File, bool bModified)
{
    PE_ASSERT(!bRenderingFrame);
    Scene->CopyFrom(Copy);
    AnimationSystem->Reset();
    SceneFile = File;
    bSceneModified = bModified;
    if (Application)
    {
        Application->OnSceneChanged(*this, PSceneChange::Restored);
    }
}

const PPath& PEngine::GetSceneFile() const
{
    return SceneFile;
}

bool PEngine::IsSceneModified() const
{
    return bSceneModified;
}

void PEngine::MarkSceneModified()
{
    bSceneModified = true;
}

void PEngine::SetViewCamera(PEntityHandle Entity)
{
    ViewCamera = Entity;
}

PEntityHandle PEngine::GetViewCamera() const
{
    return ViewCamera;
}

void PEngine::SetViewOverride(const PMatrix& CameraToWorld, const PCameraComponent& Lens)
{
    OverrideCameraToWorld = CameraToWorld;
    OverrideLens = Lens;
    bViewOverridden = true;
}

void PEngine::ClearViewOverride()
{
    bViewOverridden = false;
}

bool PEngine::IsViewOverridden() const
{
    return bViewOverridden;
}

void PEngine::SetViewJitter(const PVector2& Pixels)
{
    ViewJitter = Pixels;
}

const PViewConstants& PEngine::GetViewConstants() const
{
    return ViewConstants;
}

PViewConstants PEngine::MakeViewConstants(int32 Width, int32 Height) const
{
    PViewConstants Constants;
    Constants.ViewSize = {static_cast<float>(Width), static_cast<float>(Height)};
    Constants.InverseViewSize = PVector2::One / Constants.ViewSize;
    PMatrix CameraToWorld;
    PCameraComponent Lens;
    if (!FindView(CameraToWorld, Lens))
    {
        return Constants;
    }

    // The values can come from a file or an editor, and MakePerspective() only takes these.
    constexpr float MinVerticalFov = 0.01f;
    constexpr float MinNearPlane = 0.01f;
    const float VerticalFov = PMath::Clamp(Lens.VerticalFov, MinVerticalFov, PMath::Pi - MinVerticalFov);
    const float NearPlane = PMath::Max(Lens.NearPlane, MinNearPlane);
    const float AspectRatio = Constants.ViewSize.X / Constants.ViewSize.Y;
    return PViewConstants::Make(
        CameraToWorld,
        PMatrix::MakePerspective(VerticalFov, AspectRatio, NearPlane),
        Constants.ViewSize,
        NearPlane,
        Lens.GetExposure());
}

void PEngine::RunFrames()
{
    OutputWidth = SwapChain->GetWidth();
    OutputHeight = SwapChain->GetHeight();
    const double StartSeconds = PPlatformTime::GetSeconds();
    double LastSeconds = 0.0;
    bool bFirstFrame = true;

    // Comes before the parts of a frame in the list.
    PCpuTimes::Begin(FrameScopeName);

    while (true)
    {
        Window->PumpMessages();
        const bool bCloseRequested = Window->ConsumeCloseRequest();
        if (std::exchange(bExitRequested, false) || bCloseRequested)
        {
            if (Application->CanClose(*this))
            {
                Window->Close();
            }
            else if (Window->IsMinimized())
            {
                // The application may have a question.
                Window->Restore();
            }
        }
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

        SwapChain->Resize(Window->GetWidth(), Window->GetHeight());
        NotifyResize();

        const double Seconds = PPlatformTime::GetSeconds();
        const double DeltaSeconds = bFirstFrame ? 0.0 : Seconds - LastSeconds;
        LastSeconds = Seconds;
        if (!bFirstFrame)
        {
            UpdateCpuTimes(DeltaSeconds);
        }
        bFirstFrame = false;

        ShaderWatcher->Tick();
        ShaderLibrary->Tick();
        PipelineCache->Tick();
        AssetWatcher->Tick(Seconds);
        if (PassFiles->Tick(Seconds - StartSeconds, std::min<double>(DeltaSeconds, MaxDeltaSeconds)))
        {
            RenderGraphPool->ForgetReportedErrors();
        }
        if (bGuiInputDisabled && !Window->IsMouseCaptured())
        {
            // The window lost focus.
            SetMouseCaptured(false);
        }
        Gui->BeginFrame();
        HandleShortcuts();

        const float FrameSeconds = std::min(static_cast<float>(DeltaSeconds), MaxDeltaSeconds);
        if (bPlaying)
        {
            if (!bPlayPaused)
            {
                PE_CPU_SCOPE("UpdatePlay");
                Application->UpdatePlay(*this, FrameSeconds);
            }
            PE_CPU_SCOPE("Animation");
            AnimationSystem->Update(*Scene, *AssetManager, bPlayPaused ? 0.0f : FrameSeconds);
        }

        // Before the windows of the engine: a dock space has to come before the windows in it.
        {
            PE_CPU_SCOPE("Update");
            Application->Update(*this, FrameSeconds);
        }
        NotifyResize();
        {
            PE_CPU_SCOPE("DebugUi");
            DebugUi->Draw(*this, DeltaSeconds);
            DebugUi->DrawDebugView(*this);
            DebugUi->DrawShaderErrors(*this);
        }
        {
            PE_CPU_SCOPE("Extract");
            Renderer->Extract(*Scene);
        }
        RenderFrame();
        if (ShaderLibrary->GetCompilingCount() == 0)
        {
            // Until here, the window would show the default material instead.
            PipelineCache->SetBackground(true);
        }
        {
            PE_CPU_SCOPE("Present");
            SwapChain->Present();
        }
        PRenderDoc::Tick();
    }
}

void PEngine::UpdateCpuTimes(double FrameSeconds)
{
    PCpuTimes::End(PCpuTimes::Begin(FrameScopeName), FrameSeconds);
    PCpuTimes::EndFrame();
    if (!Benchmark)
    {
        return;
    }
    Benchmark->AddFrame(*this, FrameSeconds);
    if (!Benchmark->IsFinished())
    {
        return;
    }
    const PResult<void> Saved = Benchmark->Save(*this);
    if (Saved.IsOk())
    {
        Benchmark.Reset();
    }
    else
    {
        PE_LOG(LogLaunch, Error, "Failed to save the benchmark: {}", Saved.GetError());
    }
    RequestExit();
}

PCommandList& PEngine::BeginDeviceFrame()
{
    PE_CPU_SCOPE("WaitForGpu");
    return Device->BeginFrame();
}

void PEngine::HandleShortcuts()
{
    const PInput& Input = Window->GetInput();
    if (PRenderDoc::IsAvailable() && Input.WasKeyPressed(PKey::F12) && Input.IsKeyDown(PKey::Alt) &&
        !Input.IsKeyDown(PKey::Control) && !Input.IsKeyDown(PKey::Shift))
    {
        PRenderDoc::CaptureFrame();
    }
}

void PEngine::NotifyResize()
{
    const PTextureDesc& Desc = Device->GetTexture(GetOutputTexture()).GetDesc();
    if (Desc.Width != OutputWidth || Desc.Height != OutputHeight)
    {
        OutputWidth = Desc.Width;
        OutputHeight = Desc.Height;
        Application->OnResize(*this, OutputWidth, OutputHeight);
    }
}

PTextureHandle PEngine::GetOutputTexture() const
{
    return ViewportTexture.IsValid() ? ViewportTexture : SwapChain->GetCurrentBackBuffer();
}

void PEngine::DestroyEntities(const PArray<PEntityHandle>& Roots)
{
    for (const PEntityHandle Root : Roots)
    {
        if (!Scene->IsTransient(Root))
        {
            DetachTransient(*Scene, Root);
            Scene->DestroyEntity(Root);
        }
    }
}

void PEngine::FinishSceneChange(const PPath& File)
{
    SceneFile = File;
    bSceneModified = false;
    AnimationSystem->Reset();
    if (Application)
    {
        Application->OnSceneChanged(*this, PSceneChange::Replaced);
    }
}

void PEngine::RenderFrame()
{
    bRenderingFrame = true;
    PCommandList& List = BeginDeviceFrame();
    {
        PE_CPU_SCOPE("UploadAssets");
        AssetManager->UploadPending(List);
    }
    {
        PE_CPU_SCOPE("Upload");
        Renderer->Upload(List);
        Application->Upload(*this, List);
    }
    const PTextureHandle Output = GetOutputTexture();
    List.Transition(Output, PTextureState::RenderTarget);
    List.ClearRenderTarget(Output, {0.0f, 0.0f, 0.0f, 1.0f});

    PRenderGraph Graph(*RenderGraphPool, *RenderExtensions);
    Graph.ImportTexture(PFrameResource::BackBuffer, Output);
    {
        PE_CPU_SCOPE("BuildGraph");
        BuildRenderGraph(Graph);
    }
    {
        PE_CPU_SCOPE("ExecuteGraph");
        Graph.Execute(List);
    }
    RenderGraphPool->EndFrame();

    const PTextureHandle DebugViewTexture = RenderGraphPool->GetDebugViewTexture();
    if (DebugViewTexture.IsValid())
    {
        List.Transition(DebugViewTexture, PTextureState::ShaderResource);
    }
    const PTextureHandle BackBuffer = SwapChain->GetCurrentBackBuffer();
    List.Transition(BackBuffer, PTextureState::RenderTarget);
    if (ViewportTexture.IsValid())
    {
        List.Transition(ViewportTexture, PTextureState::ShaderResource);
        List.ClearRenderTarget(BackBuffer, {0.0f, 0.0f, 0.0f, 1.0f});
    }
    {
        PE_CPU_SCOPE("Gui");
        List.BeginMarker("ImGui");
        Gui->Render(List, BackBuffer);
        List.EndMarker();
    }
    List.Transition(BackBuffer, PTextureState::Common);
    Device->EndFrame();
    bRenderingFrame = false;
}

void PEngine::BuildRenderGraph(PRenderGraph& Graph)
{
    const PGraphTextureDesc& BackBufferDesc = Graph.GetTextureDesc(PFrameResource::BackBuffer);
    PGraphTextureDesc ColorDesc;
    ColorDesc.Width = BackBufferDesc.Width;
    ColorDesc.Height = BackBufferDesc.Height;
    ColorDesc.Format = PPixelFormat::R16G16B16A16Float;
    PGraphTextureDesc DepthDesc = ColorDesc;
    DepthDesc.Format = PPixelFormat::D32Float;
    Graph.CreateTexture(PSceneResource::SceneColor, ColorDesc);
    Graph.CreateTexture(PSceneResource::SceneDepth, DepthDesc);

    UpdateViewConstants(ColorDesc.Width, ColorDesc.Height);
    Graph.SetViewConstants(UploadConstants(*Device, ViewConstants));

    PFrameConstants FrameConstants;
    FrameConstants.AmbientColor = Renderer->GetAmbientColor();
    FrameConstants.LightBuffer = Renderer->GetLightBufferIndex();
    FrameConstants.LightCount = static_cast<uint32>(Renderer->GetLightCount());
    FrameConstants.DirectionalLightCount = static_cast<uint32>(Renderer->GetDirectionalLightCount());
    FrameConstants.DfgTable = Renderer->GetDfgTableIndex();
    FrameConstants.FrameIndex = FrameIndex++;
    Graph.SetFrameConstants(UploadConstants(*Device, FrameConstants));

    if (Renderer->NeedsSkinning())
    {
        Graph.AddComputePass(PFramePass::Skinning, Renderer->GetSkinningShader())
            .AlwaysRun()
            .Execute(
                [this](PRenderGraphContext& Context)
                {
                    Renderer->Skin(Context);
                });
    }
    Graph.AddRasterPass(PFramePass::Clear)
        .Write(PSceneResource::SceneColor, PLoadAction::Clear)
        .Write(PSceneResource::SceneDepth, PLoadAction::Clear)
        .Execute(
            [](PRenderGraphContext&)
            {
            });
    Application->BuildRenderGraph(*this, Graph);
    Graph.AddRasterPass(PFramePass::Opaque)
        .Write(PSceneResource::SceneColor)
        .Write(PSceneResource::SceneDepth)
        .Execute(
            [this](PRenderGraphContext& Context)
            {
                Renderer->DrawOpaque(Context, ViewConstants.WorldToClip);
            });
    Graph.AddRasterPass(PFramePass::Translucent)
        .Write(PSceneResource::SceneColor)
        .Write(PSceneResource::SceneDepth)
        .Execute(
            [this](PRenderGraphContext& Context)
            {
                Renderer->DrawTranslucent(Context, ViewConstants.WorldToClip, ViewConstants.CameraPosition);
            });

    // The post process of the engine will be between the two hooks.
    Graph.RunHook(PHook::BeforePostProcess);
    Graph.RunHook(PHook::AfterPostProcess);

    Graph.AddFullscreenPass(PFramePass::Output, OutputShader)
        .Read(PSceneResource::SceneColor)
        .Write(PFrameResource::BackBuffer)
        .Execute(
            [](PRenderGraphContext& Context)
            {
                POutputConstants Constants;
                Constants.SourceIndex = Context.GetIndex(PSceneResource::SceneColor);
                Context.GetCommandList().SetDrawConstants(Constants);
            });
}

const PCameraComponent* PEngine::FindViewCamera() const
{
    return Scene->IsAlive(ViewCamera) ? std::as_const(*Scene).FindComponent<PCameraComponent>(ViewCamera) : nullptr;
}

bool PEngine::FindView(PMatrix& OutCameraToWorld, PCameraComponent& OutLens) const
{
    if (bViewOverridden)
    {
        OutCameraToWorld = OverrideCameraToWorld;
        OutLens = OverrideLens;
        return true;
    }
    const PCameraComponent* Camera = FindViewCamera();
    if (!Camera)
    {
        return false;
    }
    OutCameraToWorld = Scene->GetWorldMatrix(ViewCamera);
    OutLens = *Camera;
    return true;
}

void PEngine::UpdateViewConstants(int32 Width, int32 Height)
{
    const PVector2 LastJitter = ViewConstants.Jitter;
    ViewConstants = MakeViewConstants(Width, Height);
    if (!bViewOverridden && !FindViewCamera())
    {
        bHasLastView = false;
        return;
    }

    const PMatrix WorldToClip = ViewConstants.WorldToClip;
    ViewConstants.AddJitter(ViewJitter);
    ViewConstants.PrevJitter = bHasLastView ? LastJitter : ViewConstants.Jitter;
    if (bHasLastView)
    {
        ViewConstants.PrevWorldToClip = LastWorldToClip;
    }
    LastWorldToClip = WorldToClip;
    bHasLastView = true;
}
