#pragma once

#include "Asset/MaterialAsset.h"
#include "Asset/MeshAsset.h"
#include "Asset/SkeletonAsset.h"
#include "Asset/TextureAsset.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Frustum.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Name.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderParameters.h"
#include "Renderer/LightData.h"
#include "Renderer/MeshPass.h"
#include "Renderer/ObjectData.h"
#include "RHI/Buffer.h"
#include "Scene/Entity.h"
#include "Scene/MeshComponent.h"

class PAssetManager;
class PCommandList;
class PDevice;
class PRenderGraphContext;
class PScene;
struct PGuid;

struct PShadingModel
{
    PString Name;

    // Of the file that defines Shade(). See ShadingModel.hlsl.
    PString VirtualPath;
};

// Draws the scene. Use it only on the thread that runs the frames.
class PRenderer
{
public:
    static constexpr int32 InitialObjectCapacity = 1024;
    static constexpr int32 InitialLightCapacity = 64;
    static constexpr int32 InitialSkinMatrixCapacity = 256;
    static constexpr int32 InitialSkinningObjectCapacity = 64;
    static constexpr int32 InitialMorphWeightCapacity = 256;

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

    // The index of PEngineAssets::DfgTable in the descriptor heap.
    uint32 GetDfgTableIndex() const;

    // Lets materials choose the shading model by its name. A name that is registered already gets the new file, also
    // "Default", which the engine registers. Call it before the first frame.
    void RegisterShadingModel(PStringView Name, PStringView VirtualPath);

    // In the order of registration.
    const PArray<PShadingModel>& GetShadingModels() const;

    // Whether the name is registered.
    bool HasShadingModel(const PString& Name) const;

    // Lets Draw() draw the scene with the pass shader. Each pass needs its own name. Call it before the first frame.
    PMeshPassHandle RegisterMeshPass(const PMeshPassDesc& Desc);

    // The passes of the engine.
    PMeshPassHandle GetOpaquePass() const;
    PMeshPassHandle GetTranslucentPass() const;

    // Copies what the frame draws from the scene, and loads the meshes, the materials, the textures and the shaders
    // of all mesh passes that are not loaded yet. Call it before PDevice::BeginFrame().
    void Extract(const PScene& Scene);

    // Records the copies of the object buffer, of the light buffer, of what Skin() reads and of the parameters that
    // changed. Call it before the passes run.
    void Upload(PCommandList& List);

    // Moves the vertices of the objects with bones or morph targets whose pose changed. Call it in a compute pass with
    // GetSkinningShader(), before the passes that draw them. Without the call they keep the last pose, or are not drawn
    // if they have none.
    void Skin(PRenderGraphContext& Context);

    // False if Skin() has nothing to do in this frame.
    bool NeedsSkinning() const;
    PShaderHandle GetSkinningShader() const;

    // Draws the mesh entities whose materials the pass draws. The default material replaces the ones whose shaders are
    // not ready. Call it in a raster pass.
    void Draw(PRenderGraphContext& Context, const PMeshDrawArgs& Args);

    // Draw() with GetOpaquePass(), culled with the view. The raster pass needs a color and a depth target.
    void DrawOpaque(PRenderGraphContext& Context, const PMatrix& WorldToClip);

    // Draw() with GetTranslucentPass(), culled with the view, from back to front.
    void DrawTranslucent(PRenderGraphContext& Context, const PMatrix& WorldToClip, const PVector3& ViewOrigin);

    // Off draws all objects, also with PMeshDrawArgs::bCull.
    void SetFrustumCulling(bool bEnabled);
    bool IsFrustumCulling() const;

    // The objects outside the view of the last DrawOpaque() or DrawTranslucent().
    int32 GetCulledObjectCount() const;

    // Of the last Extract().
    int32 GetObjectCount() const;

    // The sections of them. A mesh pass draws the ones whose materials it draws.
    int32 GetDrawCount() const;

    // The objects that Skin() moves when their pose changes: with bones, or with a morph target whose weight is not 0.
    int32 GetSkinnedObjectCount() const;

    // The ones of them with such a morph target, and the sum of the vertices of all of them.
    int32 GetMorphedObjectCount() const;
    int32 GetSkinnedVertexCount() const;

    // Whose object each ObjectIndex of MeshPass.hlsl is. Invalid for the ones that no object has. Of the last
    // Extract(), so it can change every frame.
    const PArray<PEntityHandle>& GetObjectEntities() const;

    // Of the last Extract(), without the ambient lights. The directional lights come first in the buffer.
    int32 GetLightCount() const;
    int32 GetDirectionalLightCount() const;

    // The index of the light of the entity in the light buffer, for shaders that treat one light differently. IndexNone
    // if it is not there, for example because it has no intensity. Of the last Extract(), so it can change every frame.
    int32 FindLightIndex(PEntityHandle Entity) const;

    // In nit, the sum of the ambient lights of the last Extract().
    const PVector3& GetAmbientColor() const;

    // The index of the StructuredBuffer<PLightData> in the descriptor heap. Valid without lights.
    // Upload() can change it.
    uint32 GetLightBufferIndex() const;

    // A pixel shader with the surface file, whose parameters the materials of the surface set. They are the same with
    // each shading model. nullptr if the last Extract() did not use the surface. SurfacePath is virtual.
    const PShader* FindSurfaceShader(const PString& SurfacePath) const;

    // Whether the last Extract() draws the mesh, or uses a material that has the texture. Both search everything that
    // it draws.
    bool UsesMesh(const PGuid& Mesh) const;
    bool UsesTexture(const PGuid& Texture) const;

    // False while a shader that the last Extract() needs is compiled. Draw() replaces the ones with an error.
    bool AreShadersReady() const;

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

        // The one flag of the material.
        PMeshPassMaterials BlendMode = PMeshPassMaterials::Opaque;
        bool bMirrored = false;

        // Into SkinnedObjects. IndexNone if Skin() does not move the object.
        int32 SkinIndex = IndexNone;
    };

    // For SortDraws().
    struct PDrawOrder
    {
        uint64 Key = 0;

        // Into Draws.
        int32 Index = 0;
    };

    // An object whose vertices Skin() moves. Keeps its buffers while its entity is drawn and it is moved.
    struct PSkinnedObject
    {
        PMeshAssetHandle Mesh;

        // The first of PMeshAsset::VertexBuffers when the buffers were made, to see that the mesh is another one.
        PBufferHandle Source;
        int32 VertexCount = 0;

        // The pose. Empty if no bones move the object, and if all weights are 0.
        PArray<PMatrix> Matrices;
        PArray<float> Weights;

        // Whether Skin() has yet to write the pose. Only then the pose is in SkinMatrices and MorphWeights, from these.
        bool bNeedsSkinning = false;
        int32 FirstMatrix = 0;
        int32 FirstWeight = 0;

        // What Skin() writes. The positions alternate, so that one has the ones of the last frame.
        PBufferHandle Positions[2];
        PBufferHandle Normals;

        // The last one that was written.
        int32 PositionIndex = 0;
        bool bWritten = false;

        // In the current frame, over the pose of the last one.
        bool bMoved = false;
    };

    struct PMeshPass
    {
        PMeshPassDesc Desc;
        PShaderHandle VertexShader;

        // For PCpuTimes.
        PName DrawName;
    };

    // The pixel shader for a pass shader file, a surface file and a shading model file. Each blend mode has its own,
    // and two-sided materials too. Mesh passes with the same file share them.
    struct PSurfaceShader
    {
        PString PassShaderPath;
        PString SurfacePath;
        bool bTwoSided = false;

        // In the current frame.
        bool bUsed = false;

        // Counted as a user of the shader, because the last Extract() used it.
        bool bShaderLoaded = false;

        // Invalid for the materials that a pass draws without a pixel shader.
        PShaderHandle PixelShader;

        // For the Draw() with the number in DrawNumbers. The second ones are for mirrored objects.
        PPipelineHandle Pipelines[2];
        uint32 DrawNumbers[2] = {};

        // Of the layout of the parameters in this version of the shader. 0 if the shader reads none.
        uint64 ParameterHash = 0;
        uint32 ParameterHashVersion = 0;
    };

    // What the GPU needs of a material.
    struct PRenderMaterial
    {
        // In the current frame.
        bool bUsed = false;

        // PMaterialAsset::ChangeCount, the RegistrationCount and PAssetManager::GetTextureRevision() when the last
        // Extract() used it. The shaders are found again when one of the first two changes, and the textures and the
        // parameters when any of them changes.
        uint32 ChangeCount = 0;
        uint32 RegistrationCount = 0;
        uint64 TextureRevision = 0;

        // Whether Buffer has the parameters for them and for ParameterVersion, a version of the shader.
        bool bUploaded = false;
        uint32 ParameterVersion = 0;

        // Into SurfaceShaders, for each mesh pass. IndexNone if the pass does not draw the material.
        PArray<int32> ShaderIndices;

        // The one of them whose parameters Buffer has.
        int32 ParameterShaderIndex = 0;
        uint64 ParameterHash = 0;

        // Holds Bytes. Its index is for the draw constants.
        PBufferHandle Buffer;
        PArray<uint8> Bytes;
        uint32 ParameterIndex = 0;
        float AlphaCutoff = 0.0f;

        // Names of values that were logged because they do not match, for this version of the shader and this revision
        // of the material.
        uint32 ReportedVersion = 0;
        uint32 ReportedRevision = 0;
        PArray<PString> ReportedNames;

        // PMaterialAsset::Revision + 1 when an unknown shading model was logged.
        uint32 ReportedShadingModel = 0;
    };

    // A section of a mesh with the material that draws it.
    struct PRenderSection
    {
        uint32 FirstIndex = 0;
        uint32 IndexCount = 0;
        PMaterialAssetHandle Material;

        // The one flag of the material.
        PMeshPassMaterials BlendMode = PMeshPassMaterials::Opaque;
    };

    // What the renderer keeps of a mesh while PAssetManager::GetRevision() is the same.
    struct PRenderMesh
    {
        PMeshAssetHandle Mesh;
        uint64 AssetRevision = 0;

        // Without overrides.
        PArray<PRenderSection> Sections;
    };

    // Where the last Extract() that had the entity put it.
    struct PObjectRecord
    {
        PEntityHandle Entity;

        // Stays the same while the entity is drawn.
        int32 ObjectIndex = IndexNone;
        uint32 ExtractNumber = 0;

        // In the last Extract().
        bool bMoved = false;
        bool bMirrored = false;

        // What LoadMesh() returned for MeshGuid, if it was valid.
        PGuid MeshGuid;
        PMeshAssetHandle Mesh;
        uint64 AssetRevision = 0;

        // The sections of Mesh with these overrides, if there are any. Empty until they are needed.
        PArray<PMaterialOverride> Overrides;
        PArray<PRenderSection> Sections;

        // Into SkinnedObjects. IndexNone if Skin() does not move the object.
        int32 SkinIndex = IndexNone;

        // Where its draws are in ObjectDraws.
        int32 FirstDraw = 0;
        int32 DrawCount = 0;

        // Whether the mesh changed since its bounds were found, and the bounds of the mesh in object space.
        bool bNewBounds = true;
        bool bSkinnedMesh = false;
        PVector3 MeshCenter;
        PVector3 MeshExtent;

        // Whether the sections changed since its draws were written, and whether they are the ones of the record.
        bool bNewSections = true;
        bool bOwnSections = false;

        // The last ones that were logged because they do not match.
        PBufferHandle ReportedSkin;
        PSkeletonAssetHandle ReportedSkeleton;
    };

    // What Skin() needs of an object. Matches PSkinningObject in Skinning.hlsl.
    struct PSkinningObject
    {
        uint32 PositionBuffer = 0;
        uint32 NormalBuffer = 0;

        // PDevice::InvalidDescriptorIndex if no bones move the object.
        uint32 SkinBuffer = 0;
        uint32 MatrixBuffer = 0;
        uint32 FirstMatrix = 0;
        uint32 MorphBuffer = 0;
        uint32 WeightBuffer = 0;
        uint32 FirstWeight = 0;

        // 0 if no morph targets move the object.
        uint32 WeightCount = 0;
        uint32 OutPositionBuffer = 0;
        uint32 OutNormalBuffer = 0;
        uint32 VertexCount = 0;
    };

    // Holds an array that is written every frame.
    struct PFrameBuffer
    {
        const char* Name = "";
        uint32 Stride = 0;

        // In elements.
        int32 Capacity = 0;
        PBufferHandle Handle;
    };

    // Makes one if the entity has none. It can be from an older frame.
    PObjectRecord& GetRecord(PEntityHandle Entity);

    // Whether the entity was drawn in the last frame, until UpdateObject() adds it to this one.
    bool WasDrawn(const PObjectRecord& Record) const;

    // LoadMesh(), without looking it up again while nothing changed.
    PMeshAssetHandle FindMesh(PObjectRecord& Record, const PGuid& Guid);

    // Of the mesh that FindMesh() returned. Finds the materials again only after a change. The result is valid until
    // the next call.
    const PArray<PRenderSection>& FindSections(PObjectRecord& Record, const PArray<PMaterialOverride>& Overrides);
    void
    MakeSections(PArray<PRenderSection>& Sections, PMeshAssetHandle Mesh, const PArray<PMaterialOverride>& Overrides);

    // Adds the object to the frame, and writes what changed since the last one.
    void UpdateObject(PObjectRecord& Record, const PMatrix& ObjectToWorld, int32 SkinIndex);

    // Frees the indices of the objects that the last frame had and this one has not.
    void RemoveOldObjects();

    // Call it before UpdateObject(). Returns the index into SkinnedObjects, or IndexNone if the vertices of the mesh
    // are drawn as they are.
    int32 AddSkinnedObject(const PScene& Scene, PObjectRecord& Record, PMeshAssetHandle MeshHandle);

    // The pose of the entity. nullptr if no bones move the mesh.
    const PArray<PMatrix>* FindSkinMatrices(const PScene& Scene, PObjectRecord& Record, const PMeshAsset& Mesh);

    // One for each morph target. nullptr if all are 0.
    static const PArray<float>* FindMorphWeights(const PScene& Scene, PEntityHandle Entity, const PMeshAsset& Mesh);

    // Makes SkinningObjects if NeedsSkinning(). Call it after the buffers that they refer to are uploaded.
    void MakeSkinningObjects();
    void CreateSkinnedBuffers(PSkinnedObject& Object, const PMeshAsset& Mesh, PStringView Name);
    void DestroySkinnedBuffers(const PSkinnedObject& Object);

    // Makes Draws from ObjectDraws, with the draws of the same pipeline, parameters and buffers together, for all
    // passes.
    void SortDraws();
    void SetVertexBuffers(PCommandList& List, const PRenderDraw& Draw) const;
    void ExtractLights(const PScene& Scene);
    void CreateFrameBuffer(PFrameBuffer& Buffer, int32 Capacity);

    // Makes a larger buffer, without the old data, if it has no room for Count elements. Returns whether it did.
    bool GrowFrameBuffer(PFrameBuffer& Buffer, int32 Count);

    // Copies the elements from First up to End. Data starts at the element 0.
    void UploadFrameBuffer(PCommandList& List, const PFrameBuffer& Buffer, const void* Data, int32 First, int32 End);

    // Grows the buffer and copies all of Data.
    template <typename T>
    void UploadFrameBuffer(PCommandList& List, PFrameBuffer& Buffer, const PArray<T>& Data)
    {
        GrowFrameBuffer(Buffer, Data.Num());
        UploadFrameBuffer(List, Buffer, Data.GetData(), 0, Data.Num());
    }

    // The override for the slot, the default of the mesh, or the default of the engine: the first that can be
    // loaded.
    PMaterialAssetHandle FindMaterial(const PArray<PMaterialOverride>& Overrides, const PMeshSection& Section);

    // Returns an invalid handle for an invalid GUID.
    PMaterialAssetHandle LoadMaterial(const PGuid& Guid);

    // Adds the material to the ones of the frame, and updates it.
    void UseMaterial(PMaterialAssetHandle Handle);

    // Makes what changed of the material again, and adds its shaders to the ones of the frame.
    void UpdateMaterial(PMaterialAssetHandle Handle);

    // Fills what PRenderMaterial has of the shaders.
    void FindSurfaceShaders(PRenderMaterial& Material, const PMaterialAsset& Asset, bool bDefaultMaterial);

    // nullptr if the name is not registered.
    const PShadingModel* FindShadingModel(const PString& Name) const;

    // The one of the material, or the default with a warning.
    const PShadingModel& ChooseShadingModel(PRenderMaterial& Material, const PMaterialAsset& Asset) const;

    // Adds the shader if it is a new one. The path is virtual. Returns the index into SurfaceShaders.
    int32 FindSurfaceShader(const PMeshPassDesc& Pass, const PMaterialAsset& Asset, const PString& ShadingModelPath);

    // Adds the shader to the ones of the frame, and loads it if the last frame did not use it.
    void UseSurfaceShader(PSurfaceShader& Shader);

    // So that the errors of shaders that no material uses any more are not shown.
    void ReleaseUnusedShaders();
    void UploadMaterial(PCommandList& List, PMaterialAssetHandle Handle);
    uint32 GetTextureIndex(PTextureAssetHandle Handle) const;

    // The default of the parameter if there is no value or its texture is not loaded.
    uint32 FindTextureIndex(const PShaderParameter& Parameter, const PMaterialValue* Value) const;
    void ReportMismatches(PRenderMaterial& Material, const PMaterialAsset& Asset, const PShader& Shader) const;

    // Does nothing if the shader has no new version.
    void UpdateParameterHash(PSurfaceShader& SurfaceShader) const;

    // Fills DrawKeys.
    // Which objects are in a view, for each object. Kept until the next Extract() for the passes with the same view.
    struct PCullResult
    {
        PMatrix WorldToClip;
        bool bDepthClip = true;
        int32 CulledCount = 0;
        PArray<uint8> Visible;
    };

    void FindDraws(const PMeshDrawArgs& Args);
    const PCullResult& Cull(const PMatrix& WorldToClip, bool bDepthClip);
    void UpdateBounds(PObjectRecord& Record);

    // Invalid if the material cannot be drawn. PassIndex is an index into MeshPasses, and Key has what the pass sets.
    PPipelineHandle
    FindPipeline(const PRenderMaterial& Material, int32 PassIndex, bool bMirrored, PGraphicsPipelineKey& Key);

    PDevice& Device;
    PShaderLibrary& ShaderLibrary;
    PPipelineCache& PipelineCache;
    PAssetManager& AssetManager;
    uint32 DefaultTextures[PShaderParameters::DefaultTextureCount] = {};
    uint32 DfgTableIndex = 0;

    // Indexed by PMeshPassHandle::Index.
    PArray<PMeshPass> MeshPasses;
    PMeshPassHandle OpaquePass;
    PMeshPassHandle TranslucentPass;

    // Counts the calls of RegisterMeshPass() and RegisterShadingModel().
    uint32 RegistrationCount = 0;

    // Counts the calls of Draw().
    uint32 DrawNumber = 0;

    // The render scene. An object keeps its index while it is drawn, and some have no object.
    PArray<PObjectData> ObjectData;

    // In world space, for each object. An object with a negative Extent.X is never culled, nor a free one.
    PArray<PBoundingBox> ObjectBounds;

    // Whose object each one is. Invalid if there is none.
    PArray<PEntityHandle> ObjectEntities;
    PArray<int32> FreeObjectIndices;
    int32 ObjectCount = 0;

    // The ones of them that the last frame had too.
    int32 KeptObjectCount = 0;

    // The range of ObjectData that changed since the last Upload().
    int32 FirstChangedObject = 0;
    int32 EndChangedObject = 0;

    // Sorted by SortDraws().
    PArray<PRenderDraw> Draws;

    // The same draws in the order of the scene. They stay while the objects and their sections are the same.
    PArray<PRenderDraw> ObjectDraws;

    // Used by SortDraws().
    PArray<PDrawOrder> DrawOrder;
    PArray<PDrawOrder> NextDrawOrder;

    // By PEntityHandle::Index.
    PArray<PObjectRecord> ObjectRecords;

    // Counts the calls of Extract().
    uint32 ExtractNumber = 0;
    PShaderHandle SkinningShader;

    // PShader::GetVersion() in the last Extract().
    uint32 SkinningShaderVersion = 0;
    PArray<PSkinnedObject> SkinnedObjects;

    // Of the Extract() before the last one. The ones that are still drawn moved to SkinnedObjects.
    PArray<PSkinnedObject> PrevSkinnedObjects;

    // Of the skinned objects with bNeedsSkinning.
    PArray<PMatrix> SkinMatrices;
    PArray<float> MorphWeights;

    // One for each of SkinnedObjects.
    PArray<PSkinningObject> SkinningObjects;
    PArray<PMaterialAssetHandle> UsedMaterials;
    PMaterialAssetHandle DefaultMaterial;

    // The directional lights come first.
    PArray<PLightData> LightData;

    // Whose light each one is.
    PArray<PEntityHandle> LightEntities;
    int32 DirectionalLightCount = 0;
    PVector3 AmbientColor;

    // PAssetManager::GetRevision() when the last Extract() started.
    uint64 AssetRevision = 0;

    // By PMeshAssetHandle::Index.
    PArray<PRenderMesh> Meshes;

    // By PMaterialAssetHandle::Index.
    PArray<PRenderMaterial> Materials;
    PArray<PShadingModel> ShadingModels;
    PArray<PSurfaceShader> SurfaceShaders;

    // By what makes the shaders differ.
    PMap<PString, int32> SurfaceShaderIndices;

    // Kept to reuse their memory.
    PArray<uint8> MaterialBytes;

    // For PMeshDrawArgs::Entities. Whether Draw() draws each object.
    PArray<uint8> DrawnObjects;

    static constexpr int32 MaxCullResults = 4;
    PCullResult CullResults[MaxCullResults];
    int32 CullResultCount = 0;
    int32 NextCullResult = 0;
    bool bFrustumCulling = true;

    // Of the last FindDraws() and the last DrawOpaque() or DrawTranslucent().
    int32 LastCulledCount = 0;
    int32 CulledObjectCount = 0;

    // What Draw() draws, in this order. The lower 32 bits are an index into Draws.
    PArray<uint64> DrawKeys;

    PFrameBuffer ObjectBuffer = {"Object Data", sizeof(PObjectData)};
    PFrameBuffer LightBuffer = {"Light Data", sizeof(PLightData)};
    PFrameBuffer SkinMatrixBuffer = {"Skin Matrices", sizeof(PMatrix)};
    PFrameBuffer MorphWeightBuffer = {"Morph Weights", sizeof(float)};
    PFrameBuffer SkinningObjectBuffer = {"Skinning Objects", sizeof(PSkinningObject)};
};
