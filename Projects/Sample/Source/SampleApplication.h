#pragma once

#include "Asset/TextureAsset.h"
#include "Launch/Application.h"
#include "Launch/FreeCamera.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/Buffer.h"
#include "Scene/Entity.h"

class PRenderGraphContext;

// Draws a textured triangle in the scene, and adds a post process that darkens the edges of the screen.
class PSampleApplication : public PApplication
{
public:
    PResult<void> Initialize(PEngine& Engine) override;
    void Shutdown(PEngine& Engine) override;
    void Update(PEngine& Engine, float DeltaSeconds) override;
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph) override;

private:
    void LoadScene(PEngine& Engine);
    void SaveScene(PEngine& Engine);
    void ShowUi(PEngine& Engine);
    void AddVignettePass(PEngine& Engine, PRenderGraph& Graph);
    void DrawTriangle(PEngine& Engine, PRenderGraphContext& Context);

    PTextureAssetHandle Checker;
    PBufferHandle Vertices;
    PBufferHandle Indices;
    PGraphicsPipelineKey TriangleKey;
    PFreeCamera FreeCamera;
    PEntityHandle Camera;

    // Invalid if the scene file has no triangle.
    PEntityHandle Triangle;

    PShaderHandle BackgroundShader;
    PShaderHandle VignetteShader;
    bool bUploaded = false;

    // Saving would replace the file that could not be read.
    bool bSceneLoadFailed = false;
};
