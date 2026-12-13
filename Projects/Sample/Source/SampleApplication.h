#pragma once

#include "Asset/MaterialAsset.h"
#include "Asset/MeshAsset.h"
#include "Asset/TextureAsset.h"
#include "Launch/Application.h"
#include "Launch/FreeCamera.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/ShaderLibrary.h"
#include "Rendering/SampleRendering.h"
#include "Scene/Entity.h"

class PRenderGraphContext;
class PScene;

// Draws a textured triangle and boxes with materials in the scene, adds the features of PSampleRendering, and a post
// process that darkens the edges of the screen.
class PSampleApplication : public PApplication
{
public:
    PResult<void> Initialize(PEngine& Engine) override;
    void Shutdown(PEngine& Engine) override;
    void Update(PEngine& Engine, float DeltaSeconds) override;
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph) override;

private:
    void CreateMaterials(PEngine& Engine);
    void LoadScene(PEngine& Engine);
    void SaveScene(PEngine& Engine);
    void MoveBoxes(PScene& Scene, float DeltaSeconds);
    void ShowUi(PEngine& Engine);
    void AddVignettePass(PEngine& Engine, PRenderGraph& Graph);
    void DrawTriangle(PEngine& Engine, PRenderGraphContext& Context);

    PTextureAssetHandle Checker;
    PMeshAssetHandle TriangleMesh;
    PMaterialAssetHandle MovingStripes;
    float StripesOffset = 0.0f;
    PGraphicsPipelineKey TriangleKey;
    PFreeCamera FreeCamera;
    PEntityHandle Camera;

    // Invalid if the scene file has no triangle.
    PEntityHandle Triangle;

    // To see how the rendering features follow objects. Invalid if the scene file has none.
    PEntityHandle TurningBox;
    PEntityHandle SlidingBox;
    float BoxSeconds = 0.0f;
    bool bMoveBoxes = true;

    PSampleRendering Rendering;
    PShaderHandle BackgroundShader;
    PShaderHandle VignetteShader;

    // Saving would replace the file that could not be read.
    bool bSceneLoadFailed = false;
};
