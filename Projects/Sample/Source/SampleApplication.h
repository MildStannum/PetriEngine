#pragma once

#include "Launch/Application.h"
#include "RenderCore/PipelineCache.h"
#include "RHI/Buffer.h"
#include "RHI/Texture.h"

class PRenderGraphContext;

// Draws a textured triangle into a texture and copies it to the back buffer.
class PSampleApplication : public PApplication
{
public:
    PResult<void> Initialize(PEngine& Engine) override;
    void Shutdown(PEngine& Engine) override;
    void Update(PEngine& Engine, float DeltaSeconds) override;
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph) override;

private:
    void DrawTriangle(PEngine& Engine, PRenderGraphContext& Context);
    void Blit(PEngine& Engine, PRenderGraphContext& Context);

    PTextureHandle Checker;
    PBufferHandle Vertices;
    PBufferHandle Indices;
    PGraphicsPipelineKey TriangleKey;
    PGraphicsPipelineKey BlitKey;
    bool bUploaded = false;
};
