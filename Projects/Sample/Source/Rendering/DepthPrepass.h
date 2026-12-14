#pragma once

#include "Renderer/MeshPass.h"

class PEngine;
class PRenderGraph;

// Draws the depth of the opaque and masked meshes first, so that the opaque pass shades each pixel once.
class PDepthPrepass
{
public:
    void Initialize(PEngine& Engine);
    void ShowUi();
    void AddPass(PEngine& Engine, PRenderGraph& Graph);

    bool IsEnabled() const
    {
        return bEnabled;
    }

    void SetEnabled(bool bInEnabled)
    {
        bEnabled = bInEnabled;
    }

private:
    PMeshPassHandle MeshPass;
    bool bEnabled = true;
};
