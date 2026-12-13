#pragma once

#include "Asset/MaterialAsset.h"
#include "Asset/MeshAsset.h"
#include "Asset/TextureAsset.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderParameters.h"
#include "Renderer/ObjectData.h"
#include "RHI/Buffer.h"

class PAssetManager;
class PCommandList;
class PDevice;
class PRenderGraphContext;
class PScene;
struct PMeshComponent;

// Draws the scene. Use it only on the thread that runs the frames.
class PRenderer
{
public:
    static constexpr int32 InitialObjectCapacity = 1024;

    // All must outlive the renderer.
    PRenderer(
        PDevice& InDevice,
        PShaderLibrary& InShaderLibrary,
        PPipelineCache& InPipelineCache,
        PAssetManager& InAssetManager);
    ~PRenderer();

    PRenderer(const PRenderer&) = delete;
    PRenderer& operator=(const PRenderer&) = delete;

    // The indices of the engine textures in the descriptor heap, for PShaderParameters::SetDefaultTextures().
    const uint32* GetDefaultTextures() const;

    // Copies what the frame draws from the scene, and loads the meshes, the materials, the textures and the surface
    // shaders that are not loaded yet. Call it before PDevice::BeginFrame().
    void Extract(const PScene& Scene);

    // Records the copies of the object buffer and of the parameters that changed. Call it before the passes run.
    void Upload(PCommandList& List);

    // Draws the mesh entities. Call it in a raster pass with a color and a depth target.
    void DrawOpaque(PRenderGraphContext& Context);

    // Of the last Extract().
    int32 GetObjectCount() const;

    // The pixel shader with the surface file, whose parameters the materials of the surface set. nullptr if the last
    // Extract() did not use the surface. SurfacePath is virtual.
    const PShader* FindSurfaceShader(const PString& SurfacePath) const;

    // Whether a surface file is compiled into the shader. Its parameters come from materials.
    static bool IsSurfaceShader(const PShaderDesc& Desc);

private:
    // A section of an object.
    struct PRenderDraw
    {
        int32 ObjectIndex = 0;
        PMeshAssetHandle Mesh;
        uint32 FirstIndex = 0;
        uint32 IndexCount = 0;
        PMaterialAssetHandle Material;
        bool bMirrored = false;
    };

    struct PSurface
    {
        // In the current frame.
        bool bUsed = false;

        // Counted as a user of the shader, because the last Extract() used the surface.
        bool bShaderLoaded = false;
        PShaderHandle PixelShader;

        // For the current pass. The second one is for mirrored objects. Both are invalid if one cannot be created.
        PPipelineHandle Pipelines[2];
    };

    // What the GPU needs of a material.
    struct PRenderMaterial
    {
        // In the current frame.
        bool bUsed = false;

        // Into Surfaces.
        int32 SurfaceIndex = 0;

        // Holds Bytes. Its index is for the draw constants.
        PBufferHandle Buffer;
        PArray<uint8> Bytes;
        uint32 ParameterIndex = 0;

        // Names of values that were logged because they do not match, for this version of the shader and this revision
        // of the material.
        uint32 ReportedVersion = 0;
        uint32 ReportedRevision = 0;
        PArray<PString> ReportedNames;
    };

    void CreateObjectBuffer(int32 Capacity);
    void UploadObjects(PCommandList& List);

    // The override of the component, the default of the mesh, or the default of the engine: the first that can be
    // loaded.
    PMaterialAssetHandle FindMaterial(const PMeshComponent& Component, const PMeshSection& Section);

    // Returns an invalid handle for an invalid GUID.
    PMaterialAssetHandle LoadMaterial(const PGuid& Guid);

    // Adds the material to the ones of the frame, and loads its textures.
    void UseMaterial(PMaterialAssetHandle Handle);

    // Adds the surface to the ones of the frame, and loads its shader if the last frame did not use it.
    int32 UseSurface(const PString& VirtualPath);

    // So that the errors of shaders that no material uses any more are not shown.
    void ReleaseUnusedSurfaces();
    void UploadMaterial(PCommandList& List, PMaterialAssetHandle Handle);
    uint32 GetTextureIndex(PTextureAssetHandle Handle) const;

    // The default of the parameter if there is no value or its texture is not loaded.
    uint32 FindTextureIndex(const PShaderParameter& Parameter, const PMaterialValue* Value) const;
    void ReportMismatches(PRenderMaterial& Material, const PMaterialAsset& Asset, const PShader& Shader) const;
    void UpdatePipelines(const PRenderGraphContext& Context);

    PDevice& Device;
    PShaderLibrary& ShaderLibrary;
    PPipelineCache& PipelineCache;
    PAssetManager& AssetManager;
    uint32 DefaultTextures[PShaderParameters::DefaultTextureCount] = {};

    // Without the pixel shader, which the surface gives.
    PGraphicsPipelineKey PipelineKey;

    // The render scene.
    PArray<PObjectData> ObjectData;
    PArray<PRenderDraw> Draws;
    PArray<PMaterialAssetHandle> UsedMaterials;
    PMaterialAssetHandle DefaultMaterial;

    // By PMaterialAssetHandle::Index.
    PArray<PRenderMaterial> Materials;
    PArray<PSurface> Surfaces;

    // By the virtual path of the surface.
    PMap<PString, int32> SurfaceIndices;

    // Kept to reuse its memory.
    PArray<uint8> MaterialBytes;

    // Holds ObjectData.
    PBufferHandle ObjectBuffer;
    int32 ObjectCapacity = 0;
};
