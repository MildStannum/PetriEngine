#pragma once

#include "Core/CoreTypes.h"
#include "MaterialWindow.h"

class PEngine;

// The "Engine" window, with the frame time and the settings of the engine, and the windows it opens.
class PDebugUi
{
public:
    // The values in the settings file.
    PDebugUi(bool bInVSync, bool bInGpuBasedValidation, bool bInLoadRenderDoc);

    // Call it between PGui::BeginFrame() and PGui::Render().
    void Draw(PEngine& Engine, double DeltaSeconds);

    // Call it after the windows of the application, so that they do not cover this one when it opens.
    void DrawShaderErrors(PEngine& Engine);

    // The window of PRenderGraphPool::SetDebugView(), while the view is on. Call it like DrawShaderErrors().
    void DrawDebugView(PEngine& Engine);

private:
    static constexpr double AveragePeriod = 0.5;

    void UpdateFrameTime(double DeltaSeconds);
    void DrawCaptureButton();
    void DrawShaders(PEngine& Engine);
    void DrawRenderGraph(PEngine& Engine);
    void DrawPassFiles(const PEngine& Engine);
    void DrawAssets(PEngine& Engine);
    void DrawScene(PEngine& Engine);

    // The average of the last finished period.
    double FrameSeconds = 0.0;
    double PeriodSeconds = 0.0;
    int32 PeriodFrameCount = 0;

    PMaterialWindow MaterialWindow;

    bool bVSync;
    bool bGpuBasedValidation;
    bool bLoadRenderDoc;
};
