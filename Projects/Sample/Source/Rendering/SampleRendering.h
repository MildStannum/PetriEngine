#pragma once

#include "Core/Misc/Name.h"
#include "Rendering/DepthPrepass.h"
#include "Rendering/GBuffer.h"
#include "Rendering/Ibl.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/Taa.h"

class PEngine;
class PRenderGraph;

struct PSampleFeatures
{
    // Does nothing with bGBuffer, which takes its place.
    bool bDepthPrepass = true;
    bool bGBuffer = true;
    bool bShadowMap = true;
    bool bIbl = true;
    bool bTaa = true;
};

// The rendering features that the project adds to the engine. Each has its own file.
class PSampleRendering
{
public:
    void Initialize(PEngine& Engine);
    void Shutdown(PEngine& Engine);
    void Update(PEngine& Engine);
    void SetFeatures(const PSampleFeatures& Features);
    PSampleFeatures GetFeatures() const;

    // Whether the project has the panorama that the image-based lighting needs.
    bool HasPanorama(PEngine& Engine) const;
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph);

    // Also bakes the environment. The sky clears the scene color, so a background drawn before it is culled.
    void AddSkyPass(PEngine& Engine, PRenderGraph& Graph);

private:
    // Draws with the pass constants that the shading models of the project read.
    void ReplaceMeshPass(PEngine& Engine, PName Name, bool bTranslucent);

    PDepthPrepass DepthPrepass;
    PGBuffer GBuffer;
    PIbl Ibl;
    PShadowMap ShadowMap;
    PTaa Taa;
};
