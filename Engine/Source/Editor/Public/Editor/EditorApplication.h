#pragma once

#include "Launch/Application.h"

// Runs the application of a project in the editor, with the scene in the "Viewport" window. Pass it to PEngine::Run()
// in place of the application.
class PEditorApplication : public PApplication
{
public:
    // Project must outlive this object.
    explicit PEditorApplication(PApplication& Project);

    PResult<void> Initialize(PEngine& Engine) override;
    void Shutdown(PEngine& Engine) override;
    void OnResize(PEngine& Engine, int32 Width, int32 Height) override;
    void Update(PEngine& Engine, float DeltaSeconds) override;
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph) override;

private:
    void DrawMenuBar();
    void DrawDockSpace();

    PApplication& Project;
    bool bResetLayout = false;
};
