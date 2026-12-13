#pragma once

#include "Core/Misc/Name.h"
#include "Rendering/DepthPrepass.h"
#include "Rendering/ShadowMap.h"

class PEngine;
class PRenderGraph;

// The rendering features that the project adds to the engine. Each has its own file.
class PSampleRendering
{
public:
    void Initialize(PEngine& Engine);
    void Update();
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph);

private:
    // Draws with the pass constants that the shading models of the project read.
    void ReplaceMeshPass(PEngine& Engine, PName Name, bool bTranslucent);

    PDepthPrepass DepthPrepass;
    PShadowMap ShadowMap;
};
