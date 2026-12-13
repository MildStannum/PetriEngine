#pragma once

#include "Asset/MeshAsset.h"
#include "Asset/TextureAsset.h"
#include "Launch/Application.h"
#include "Launch/FreeCamera.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/ShaderLibrary.h"
#include "Scene/Entity.h"

class PRenderGraphContext;
struct PMatrix;

// Draws a textured triangle and the meshes in the scene, and adds a post process that darkens the edges of the screen.
class PSampleApplication : public PApplication
{
public:
    PResult<void> Initialize(PEngine& Engine) override;
    void Update(PEngine& Engine, float DeltaSeconds) override;
    void BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph) override;

private:
    void LoadScene(PEngine& Engine);
    void SaveScene(PEngine& Engine);
    void ShowUi(PEngine& Engine);
    void AddVignettePass(PEngine& Engine, PRenderGraph& Graph);

    // Uploads the meshes of the entities.
    void LoadMeshes(PEngine& Engine);
    void DrawScene(PEngine& Engine, PRenderGraphContext& Context);

    // Does nothing until the shaders of the key compile for the first time.
    void DrawMesh(
        PEngine& Engine,
        PRenderGraphContext& Context,
        PGraphicsPipelineKey& Key,
        PMeshAssetHandle Mesh,
        const PMatrix& ObjectToWorld);

    PTextureAssetHandle Checker;
    PMeshAssetHandle TriangleMesh;
    PGraphicsPipelineKey TriangleKey;
    PGraphicsPipelineKey MeshKey;
    PFreeCamera FreeCamera;
    PEntityHandle Camera;

    // Invalid if the scene file has no triangle.
    PEntityHandle Triangle;

    PShaderHandle BackgroundShader;
    PShaderHandle VignetteShader;

    // Saving would replace the file that could not be read.
    bool bSceneLoadFailed = false;
};
