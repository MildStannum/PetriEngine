#pragma once

#include "Launch/Application.h"
#include "RenderCore/PipelineCache.h"
#include "RHI/Buffer.h"

class PDevice;

// Draws a textured triangle into a texture and copies it to the back buffer.
class PSampleApplication : public PApplication
{
public:
    PResult<void> Initialize(PEngine& Engine) override;
    void Shutdown(PEngine& Engine) override;
    void OnResize(PEngine& Engine, int32 Width, int32 Height) override;
    void Update(PEngine& Engine, float DeltaSeconds) override;
    void Render(PEngine& Engine, PCommandList& List, PTextureHandle BackBuffer) override;

private:
    void CreateSceneTextures(PDevice& Device, int32 Width, int32 Height);

    PTextureHandle SceneColor;
    PTextureHandle SceneDepth;
    PTextureHandle Checker;
    PBufferHandle Vertices;
    PBufferHandle Indices;
    PGraphicsPipelineKey TriangleKey;
    PGraphicsPipelineKey BlitKey;
    bool bUploaded = false;
};
