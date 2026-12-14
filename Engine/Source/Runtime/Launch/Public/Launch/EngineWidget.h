#pragma once

#include "RenderCore/RenderGraphPool.h"

class PEngine;

// Parts of the "Engine" window, which other windows can also show.
class PEngineWidget
{
public:
    // "Capture Frame". Tells why if RenderDoc cannot capture.
    static void DrawCaptureButton();

    // The passes of the last frame in their order, with a box that turns each off, and the total time.
    static void DrawRenderPasses(PEngine& Engine);

    // PCpuTimes. A time includes the ones of the scopes inside.
    static void DrawCpuTimes();

    static const char* GetPassTypeName(PRenderGraphPassType Type);

    // Why the pass did not run. Empty if it did.
    static const char* GetPassStateName(const PRenderGraphPassInfo& Pass);
};
