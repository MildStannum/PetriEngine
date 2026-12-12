#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Path.h"

class PApplication;
class PDebugUi;
class PDevice;
class PGui;
class PJobQueue;
class PPipelineCache;
class PRenderGraphPool;
class PShaderCompiler;
class PShaderLibrary;
class PShaderWatcher;
class PSwapChain;
class PWindow;

struct PEngineDesc
{
    // The executable passes PE_PROJECT_DIR.
    PPath ProjectDir;
    PString WindowTitle = "Petri";
    int32 WindowWidth = 1280;
    int32 WindowHeight = 720;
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
    int32 Run(PApplication& Application);

    PWindow& GetWindow();
    PDevice& GetDevice();
    PSwapChain& GetSwapChain();
    const PShaderCompiler& GetShaderCompiler() const;
    PJobQueue& GetJobQueue();
    PShaderLibrary& GetShaderLibrary();
    PPipelineCache& GetPipelineCache();
    const PRenderGraphPool& GetRenderGraphPool() const;

private:
    void RunFrames(PApplication& Application);
    void RenderFrame(PApplication& Application);

    PUniquePtr<PWindow> Window;
    PUniquePtr<PDevice> Device;
    PUniquePtr<PSwapChain> SwapChain;
    PUniquePtr<PGui> Gui;
    PUniquePtr<PShaderCompiler> ShaderCompiler;
    PUniquePtr<PJobQueue> JobQueue;
    PUniquePtr<PShaderLibrary> ShaderLibrary;
    PUniquePtr<PPipelineCache> PipelineCache;
    PUniquePtr<PRenderGraphPool> RenderGraphPool;
    PUniquePtr<PShaderWatcher> ShaderWatcher;
    PUniquePtr<PDebugUi> DebugUi;
};
