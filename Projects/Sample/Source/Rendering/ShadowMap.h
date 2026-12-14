#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Vector.h"
#include "Renderer/MeshPass.h"

class PEngine;
class PRenderGraph;
class PRenderGraphContext;
class PRenderGraphPass;
struct PSamplePassConstants;

// One shadow map around the camera for the first directional light.
class PShadowMap
{
public:
    void Initialize(PEngine& Engine);
    void ShowUi();
    void AddPass(PEngine& Engine, PRenderGraph& Graph);

    // For the passes that draw with the shading models of the project.
    static void DeclareRead(PRenderGraphPass& Pass);
    void SetConstants(const PRenderGraphContext& Context, PSamplePassConstants& Constants) const;

    bool IsEnabled() const
    {
        return bEnabled;
    }

    void SetEnabled(bool bInEnabled)
    {
        bEnabled = bInEnabled;
    }

private:
    // Looks along the light from the middle of the map.
    PMatrix MakeLightToWorld(const PMatrix& LightTransform, const PVector3& Center) const;

    PMeshPassHandle MeshPass;
    bool bEnabled = true;

    // The width, the height and the depth of the space with shadows, in cm.
    float Range = 4000.0f;

    // In texels of the map.
    float NormalOffset = 2.0f;

    // Of this frame.
    PMatrix WorldToShadow;
    int32 LightIndex = 0;
};
