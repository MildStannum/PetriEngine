#pragma once

#include "Core/Misc/Name.h"
#include "Rendering/DepthPrepass.h"
#include "Rendering/GBuffer.h"
#include "Rendering/Ibl.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/Taa.h"

class PEngine;
class PRenderGraph;

// The rendering features that the project adds to the engine. Each has its own file.
class PSampleRendering
{
public:
    void Initialize(PEngine& Engine);
    void Shutdown(PEngine& Engine);
    void Update(PEngine& Engine);
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph);

    // Also bakes the environment. Returns false if the project has to draw its own background.
    bool AddSkyPass(PEngine& Engine, PRenderGraph& Graph);

private:
    // Draws with the pass constants that the shading models of the project read.
    void ReplaceMeshPass(PEngine& Engine, PName Name, bool bTranslucent);

    PDepthPrepass DepthPrepass;
    PGBuffer GBuffer;
    PIbl Ibl;
    PShadowMap ShadowMap;
    PTaa Taa;
};
