#pragma once

#include "Renderer/MeshPass.h"

class PEngine;
class PRenderGraph;
class PRenderGraphContext;
class PRenderGraphPass;

// Draws the normal, the roughness and the velocity of the opaque and masked meshes with their depth. GBufferData.hlsl
// says what is in the textures. It takes the place of PDepthPrepass.
class PGBuffer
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

    // The texture is not there when the feature is off.
    static void DeclareVelocityRead(PRenderGraphPass& Pass);
    static uint32 GetVelocityIndex(const PRenderGraphContext& Context);

private:
    PMeshPassHandle MeshPass;
    bool bEnabled = true;
};
