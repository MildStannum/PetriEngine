#pragma once

#include "Core/CoreTypes.h"
#include "RenderCore/ShaderLibrary.h"

class PEngine;
class PRenderGraph;

// Temporal antialiasing: moves the picture by a part of a pixel each frame, and mixes the frame with the ones before.
// Objects that move leave trails without PGBuffer.
class PTaa
{
public:
    // The pass runs before the passes that are added to the same hook later.
    void Initialize(PEngine& Engine);
    void ShowUi();
    void Update(PEngine& Engine);

    bool IsEnabled() const
    {
        return bEnabled;
    }

    void SetEnabled(bool bInEnabled)
    {
        bEnabled = bInEnabled;
    }

private:
    void AddPass(PRenderGraph& Graph);

    PShaderHandle Shader;
    bool bEnabled = true;

    // How much of the result is this frame.
    float Weight = 0.1f;

    // Of the jitter.
    int32 SampleIndex = 0;
};
