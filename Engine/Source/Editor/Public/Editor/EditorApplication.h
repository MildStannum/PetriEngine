#pragma once

#include "Core/Memory/UniquePtr.h"
#include "Launch/Application.h"

struct PEditorState;

// Runs the application of a project in the editor, with the scene in the "Viewport" window. Pass it to PEngine::Run()
// in place of the application.
class PEditorApplication : public PApplication
{
public:
    // Project must outlive this object.
    explicit PEditorApplication(PApplication& Project);
    ~PEditorApplication() override;

    PResult<void> Initialize(PEngine& Engine) override;
    void Shutdown(PEngine& Engine) override;
    void OnResize(PEngine& Engine, int32 Width, int32 Height) override;
    void OnSceneChanged(PEngine& Engine, PSceneChange Change) override;
    bool CanClose(PEngine& Engine) override;
    void UpdatePlay(PEngine& Engine, float DeltaSeconds) override;
    void Update(PEngine& Engine, float DeltaSeconds) override;
    void Upload(PEngine& Engine, PCommandList& List) override;
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph) override;

private:
    // The parts of Update() before and after the one of the project.
    void UpdateFrame(PEngine& Engine, float DeltaSeconds);
    void DrawPanels(PEngine& Engine);
    void HandlePlayRequest(PEngine& Engine);
    void StopPlay(PEngine& Engine);
    void DrawMenuBar(const PEngine& Engine);
    void DrawToolbar(const PEngine& Engine);

    // Opens the output log if it has new errors.
    void DrawErrorButton();
    void DrawDockSpace();

    PApplication& Project;
    PUniquePtr<PEditorState> State;
    bool bResetLayout = false;
};
