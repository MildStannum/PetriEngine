#pragma once

#include "Asset/MaterialAsset.h"
#include "Asset/MeshAsset.h"
#include "Asset/TextureAsset.h"
#include "Benchmark.h"
#include "Core/Misc/Path.h"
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
    explicit PSampleApplication(const PBenchmark& InBenchmark);

    PResult<void> Initialize(PEngine& Engine) override;
    void Shutdown(PEngine& Engine) override;
    void OnSceneChanged(PEngine& Engine, PSceneChange Change) override;
    void UpdatePlay(PEngine& Engine, float DeltaSeconds) override;
    void Update(PEngine& Engine, float DeltaSeconds) override;
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph) override;

private:
    void CreateMaterials(PEngine& Engine);

    // Reads the scene file, or makes the default scene if there is none.
    void CreateScene(PEngine& Engine);
    void CreateDefaultScene(PEngine& Engine);

    // Only those that are gone, because the others can have a new name.
    void FindEntities(const PScene& Scene);
    void SaveScene(PEngine& Engine);
    void MoveBoxes(PScene& Scene, float DeltaSeconds);
    void ShowUi(PEngine& Engine);
    void AddVignettePass(PEngine& Engine, PRenderGraph& Graph);
    void DrawTriangle(PEngine& Engine, PRenderGraphContext& Context);

    PBenchmark Benchmark;
    PTextureAssetHandle Checker;
    PMeshAssetHandle TriangleMesh;
    PMaterialAssetHandle MovingStripes;
    float StripesOffset = 0.0f;
    PGraphicsPipelineKey TriangleKey;
    PFreeCamera FreeCamera;

    // FreeCamera looks where the entity did when the play started.
    bool bFollowsCamera = false;
    PEntityHandle Camera;

    // Invalid if the scene has no triangle.
    PEntityHandle Triangle;

    // To see how the rendering features follow objects. Invalid if the scene has none.
    PEntityHandle TurningBox;
    PEntityHandle SlidingBox;
    float BoxSeconds = 0.0f;
    bool bMoveBoxes = true;

    PSampleRendering Rendering;
    PShaderHandle BackgroundShader;
    PShaderHandle VignetteShader;

    // Where the default scene is saved. Empty if the scene is another one, also after the file could not be read, which
    // saving would replace.
    PPath DefaultSceneFile;
};
