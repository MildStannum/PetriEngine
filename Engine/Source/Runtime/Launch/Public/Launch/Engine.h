#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Vector.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ViewConstants.h"
#include "RHI/Texture.h"
#include "Scene/Camera.h"
#include "Scene/Entity.h"

class PAnimationSystem;
class PApplication;
class PAssetImportManager;
class PAssetManager;
class PAssetRegistry;
class PAssetWatcher;
class PBenchmarkRun;
class PCommandList;
class PDebugUi;
class PDevice;
class PGui;
class PInput;
class PJobQueue;
class PPassFiles;
class PPipelineCache;
class PRenderer;
class PRenderExtensions;
class PRenderGraph;
class PRenderGraphPool;
class PScene;
class PShaderCompiler;
class PShaderParameters;
class PShaderWatcher;
class PSwapChain;
class PWindow;
struct PBenchmarkDesc;

struct PEngineDesc
{
    // The executable passes PE_PROJECT_DIR.
    PPath ProjectDir;
    PString WindowTitle = "Petri";
    int32 WindowWidth = 1280;
    int32 WindowHeight = 720;

    // For a program that calls StartBenchmark(). The window opens off the screen and does not take the focus, and
    // RenderDoc is not loaded.
    bool bBenchmark = false;

    // Imports in the constructor the sources whose cache is missing or old, so that every asset can be loaded at once.
    // Otherwise PAssetWatcher imports them after the first frame. For runs whose frames are compared.
    bool bImportBeforeStart = false;
};

// Owns the window and the device, and runs the frame loop. Create only one in a process.
class PEngine
{
public:
    // Keeps the time from jumping after a breakpoint or a minimized window.
    static constexpr float MaxDeltaSeconds = 0.1f;

    explicit PEngine(const PEngineDesc& Desc);
    ~PEngine();

    PEngine(const PEngine&) = delete;
    PEngine& operator=(const PEngine&) = delete;

    // Runs until the window is closed. Returns the exit code of the process.
    int32 Run(PApplication& InApplication);

    // Does after the frame what closing the window does.
    void RequestExit();

    // Measures frames, writes the file and exits. Run() returns 1 if it ends without the file. Call it in
    // PApplication::Initialize() and return the error, which comes with settings that change the times. VSync is off
    // and the layout of the windows is the default one, but neither is saved.
    PResult<void> StartBenchmark(const PBenchmarkDesc& Desc);

    // Whether PApplication::UpdatePlay() is called and animations play. True unless the editor stops the time.
    bool IsPlaying() const;

    // Also ends the pause.
    void SetPlaying(bool bInPlaying);

    // A pause of the play. PApplication::UpdatePlay() is not called and the time of animations stands still, but they
    // follow changes of PAnimationComponent::Time. Does nothing unless IsPlaying(). In the editor, the view becomes the
    // one of the editor, and a project that calls this has to release the mouse if it captured it.
    void SetPlayPaused(bool bPaused);
    bool IsPlayPaused() const;

    PWindow& GetWindow();
    PDevice& GetDevice();
    const PInput& GetInput() const;

    // Captures the mouse of the window and disables the input of ImGui, or undoes both.
    // Undone when the window loses focus.
    void SetMouseCaptured(bool bCaptured);
    bool IsMouseCaptured() const;

    // Ends the frame in a texture of this size instead of the back buffer, which then only has ImGui. 0 for both goes
    // back to the back buffer. Call it in PApplication::Update(). It is for that frame and the next ones.
    void SetViewportSize(int32 Width, int32 Height);

    // For ImGui::Image(). An invalid handle without a viewport. SetViewportSize() can replace the texture.
    PTextureHandle GetViewportTexture() const;

    // Whether the mouse is over the picture of the viewport. The application that shows the viewport tells it.
    void SetViewportHovered(bool bHovered);

    // Whether the mouse is over the picture of the scene, and not over a window of ImGui.
    bool IsViewHovered() const;

    PSwapChain& GetSwapChain();
    PGui& GetGui();
    const PShaderCompiler& GetShaderCompiler() const;
    PJobQueue& GetJobQueue();
    PShaderLibrary& GetShaderLibrary();
    PShaderParameters& GetShaderParameters();
    PPipelineCache& GetPipelineCache();

    // Register hooks and passes here in PApplication::Initialize(). See Launch/FrameNames.h for the names.
    PRenderExtensions& GetRenderExtensions();
    PRenderGraphPool& GetRenderGraphPool();
    const PPassFiles& GetPassFiles() const;

    // Has the assets of the engine and the project from before PApplication::Initialize().
    PAssetRegistry& GetAssetRegistry();
    PAssetImportManager& GetAssetImportManager();

    // Load assets in PApplication::Initialize() and Update(), not while the frame is recorded.
    PAssetManager& GetAssetManager();
    const PAssetWatcher& GetAssetWatcher() const;

    PRenderer& GetRenderer();
    const PRenderer& GetRenderer() const;
    PScene& GetScene();

    // Plays the animations of the scene between PApplication::UpdatePlay() and Update(), while IsPlaying().
    const PAnimationSystem& GetAnimationSystem() const;

    // Call these in PApplication::Initialize() and Update(). Transient entities are not in scene files and stay in the
    // scene. One below an entity that is destroyed becomes a root.

    // Replaces the entities by those of the file. The scene stays as it is if it fails.
    PResult<void> LoadScene(const PPath& File);
    PResult<void> SaveScene(const PPath& File);

    // Destroys the entities.
    void NewScene();

    // Takes the scene back to a copy that PScene::CopyFrom() made of it. File and bModified are what GetSceneFile() and
    // IsSceneModified() returned then.
    void RestoreScene(const PScene& Copy, const PPath& File, bool bModified);

    // That the scene was loaded from or saved to last. Empty for a scene without a file.
    const PPath& GetSceneFile() const;

    // Whether MarkSceneModified() was called since the scene was loaded, saved or new. Changes of code do not count
    // by themselves.
    bool IsSceneModified() const;
    void MarkSceneModified();

    // The camera that the frame is drawn from. An invalid handle, a destroyed entity or an entity without
    // PCameraComponent gives identity matrices.
    void SetViewCamera(PEntityHandle Entity);
    PEntityHandle GetViewCamera() const;

    // Draws from this place instead of the view camera, until ClearViewOverride(). For a view that is not in the scene,
    // such as the one of the editor.
    void SetViewOverride(const PMatrix& CameraToWorld, const PCameraComponent& Lens);
    void ClearViewOverride();

    // False if the view is the one of the view camera.
    bool IsViewOverridden() const;

    // Moves the picture by a part of a pixel, X to the right and Y down, usually from -0.5 to 0.5. Stays until the next
    // call. Call it in PApplication::Update(). In BuildRenderGraph(), it is for the next frame.
    void SetViewJitter(const PVector2& Pixels);

    // Of the last frame that was drawn.
    const PViewConstants& GetViewConstants() const;

    // Of the view as it is now, without the jitter. The size is of the targets. Only the size is set without a camera.
    PViewConstants MakeViewConstants(int32 Width, int32 Height) const;

private:
    void RunFrames();

    // Ends the times of the last frame, and adds them to the benchmark.
    void UpdateCpuTimes(double FrameSeconds);

    // Waits until the GPU has finished an older frame.
    PCommandList& BeginDeviceFrame();
    void HandleShortcuts();
    void NotifyResize();
    void RenderFrame();

    // Without the transient ones.
    void DestroyEntities(const PArray<PEntityHandle>& Roots);
    void FinishSceneChange(const PPath& File);

    // The texture that the frame ends in.
    PTextureHandle GetOutputTexture() const;
    void BuildRenderGraph(PRenderGraph& Graph);

    // nullptr without one.
    const PCameraComponent* FindViewCamera() const;

    // Returns false without a view.
    bool FindView(PMatrix& OutCameraToWorld, PCameraComponent& OutLens) const;

    // Width and Height are of the scene textures.
    void UpdateViewConstants(int32 Width, int32 Height);

    // Null outside of Run().
    PApplication* Application = nullptr;
    bool bExitRequested = false;

    // Null without a benchmark, and after its file is written.
    PUniquePtr<PBenchmarkRun> Benchmark;
    bool bPlaying = true;
    bool bPlayPaused = false;

    PUniquePtr<PWindow> Window;
    PUniquePtr<PDevice> Device;
    PUniquePtr<PSwapChain> SwapChain;
    PUniquePtr<PGui> Gui;
    PUniquePtr<PShaderCompiler> ShaderCompiler;
    PUniquePtr<PJobQueue> JobQueue;
    PUniquePtr<PShaderLibrary> ShaderLibrary;
    PUniquePtr<PShaderParameters> ShaderParameters;
    PUniquePtr<PPipelineCache> PipelineCache;
    PUniquePtr<PRenderExtensions> RenderExtensions;
    PUniquePtr<PPassFiles> PassFiles;
    PUniquePtr<PRenderGraphPool> RenderGraphPool;
    PUniquePtr<PShaderWatcher> ShaderWatcher;
    PUniquePtr<PDebugUi> DebugUi;
    PShaderHandle OutputShader;
    PTextureHandle ViewportTexture;
    bool bViewportHovered = false;

    // Of the texture that the frame ends in.
    int32 OutputWidth = 0;
    int32 OutputHeight = 0;
    PUniquePtr<PAssetImportManager> AssetImportManager;
    PUniquePtr<PAssetRegistry> AssetRegistry;
    PUniquePtr<PAssetManager> AssetManager;
    PUniquePtr<PAssetWatcher> AssetWatcher;
    PUniquePtr<PRenderer> Renderer;
    PUniquePtr<PScene> Scene;
    PUniquePtr<PAnimationSystem> AnimationSystem;
    PPath SceneFile;
    bool bSceneModified = false;

    // The scene must not change while the frame is recorded.
    bool bRenderingFrame = false;
    PEntityHandle ViewCamera;

    // Only if bViewOverridden.
    PMatrix OverrideCameraToWorld;
    PCameraComponent OverrideLens;
    bool bViewOverridden = false;
    PVector2 ViewJitter;
    PViewConstants ViewConstants;

    // Of the last frame, without the jitter. Only if it had a camera.
    PMatrix LastWorldToClip;
    bool bHasLastView = false;
    uint32 FrameIndex = 0;
    bool bGuiInputDisabled = false;
};
