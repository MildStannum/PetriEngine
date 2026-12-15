#include "Renderer/Renderer.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/EngineAssets.h"
#include "Core/Assert.h"
#include "Core/Math/Math.h"
#include "Core/Misc/CpuTimes.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Hash.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderParameterValues.h"
#include "Renderer/RendererLog.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "Scene/Light.h"
#include "Scene/MorphComponent.h"
#include "Scene/Scene.h"
#include "Scene/SkeletonComponent.h"

#include <algorithm>
#include <bit>
#include <iterator>
#include <utility>

namespace
{
// Matches PDrawConstants in MeshPass.hlsl.
struct PMeshPassConstants
{
    uint32 ObjectBufferIndex;
    uint32 ObjectIndex;
    uint32 ParameterIndex;
    float AlphaCutoff;
    uint32 bMirrored;
    uint32 PassConstants[PMeshDrawArgs::PassConstantCount];
};

static_assert(sizeof(PMeshPassConstants) == PDevice::DrawConstantCount * sizeof(uint32));

// Matches PDrawConstants in Skinning.hlsl.
struct PSkinningConstants
{
    uint32 ObjectBufferIndex;
    uint32 ObjectIndex;
};

// Matches numthreads in Skinning.hlsl.
constexpr int32 SkinningGroupSize = 64;

// Without NewValues, Values becomes empty. Returns false if nothing changed.
template <typename T>
bool UpdatePose(PArray<T>& Values, const PArray<T>* NewValues)
{
    if (NewValues ? Values == *NewValues : Values.IsEmpty())
    {
        return false;
    }
    if (NewValues)
    {
        Values = *NewValues;
    }
    else
    {
        Values.Clear();
    }
    return true;
}

// The pass shader of the engine.
constexpr const char* EngineShaderPath = "/Engine/Shaders/Private/Opaque.hlsl";

// The quoted virtual path of the surface file.
constexpr const char* SurfaceFileDefine = "PE_SURFACE_FILE";

// The quoted virtual path of the shading model file.
constexpr const char* ShadingModelFileDefine = "PE_SHADING_MODEL_FILE";

// Only for masked materials, because a shader that discards pixels cannot test the depth early.
constexpr const char* AlphaMaskDefine = "PE_ALPHA_MASK";
constexpr const char* TranslucentDefine = "PE_TRANSLUCENT";
constexpr const char* TwoSidedDefine = "PE_TWO_SIDED";

const PMaterialValue* FindValue(const PMaterialAsset& Material, const PString& Name)
{
    for (const PMaterialValue& Value : Material.Values)
    {
        if (Value.Name == Name)
        {
            return &Value;
        }
    }
    return nullptr;
}

PMeshPassMaterials GetFlag(PBlendMode BlendMode)
{
    switch (BlendMode)
    {
        case PBlendMode::Opaque:
            return PMeshPassMaterials::Opaque;
        case PBlendMode::Masked:
            return PMeshPassMaterials::Masked;
        case PBlendMode::Translucent:
            return PMeshPassMaterials::Translucent;
    }
    return PMeshPassMaterials::None;
}
}

PRenderer::PRenderer(
    PDevice& InDevice, PShaderLibrary& InShaderLibrary, PPipelineCache& InPipelineCache, PAssetManager& InAssetManager)
    : Device(InDevice),
      ShaderLibrary(InShaderLibrary),
      PipelineCache(InPipelineCache),
      AssetManager(InAssetManager)
{
    PMeshPassDesc Pass;
    Pass.Name = "Opaque";
    Pass.ShaderPath = EngineShaderPath;
    Pass.bShadingModel = true;
    OpaquePass = RegisterMeshPass(Pass);
    Pass.Name = "Translucent";
    Pass.Materials = PMeshPassMaterials::Translucent;
    Pass.bDepthWrite = false;
    Pass.Blend = PBlendDesc::AlphaBlend();
    TranslucentPass = RegisterMeshPass(Pass);

    CreateFrameBuffer(ObjectBuffer, InitialObjectCapacity);
    CreateFrameBuffer(LightBuffer, InitialLightCapacity);
    CreateFrameBuffer(SkinMatrixBuffer, InitialSkinMatrixCapacity);
    CreateFrameBuffer(MorphWeightBuffer, InitialMorphWeightCapacity);
    CreateFrameBuffer(SkinningObjectBuffer, InitialSkinningObjectCapacity);
    PShaderDesc Skinning;
    Skinning.VirtualPath = "/Engine/Shaders/Private/Skinning.hlsl";
    Skinning.EntryPoint = "ComputeMain";
    Skinning.Stage = PShaderStage::Compute;
    SkinningShader = ShaderLibrary.Load(Skinning);
    RegisterShadingModel(PMaterialData::DefaultShadingModel, "/Engine/Shaders/ShadingModels/Default.hlsl");

    // In the order of PShaderDefaultTexture. They are never imported again, so the indices stay the same.
    const PGuid Textures[] = {PEngineAssets::WhiteTexture, PEngineAssets::BlackTexture, PEngineAssets::NormalTexture};
    static_assert(std::size(Textures) == PShaderParameters::DefaultTextureCount);
    for (int32 Index = 0; Index < PShaderParameters::DefaultTextureCount; ++Index)
    {
        DefaultTextures[Index] = GetTextureIndex(AssetManager.FindTexture(Textures[Index]));
    }
    DfgTableIndex = GetTextureIndex(AssetManager.FindTexture(PEngineAssets::DfgTable));
}

PRenderer::~PRenderer()
{
    Device.DestroyBuffer(ObjectBuffer.Handle);
    Device.DestroyBuffer(LightBuffer.Handle);
    Device.DestroyBuffer(SkinMatrixBuffer.Handle);
    Device.DestroyBuffer(MorphWeightBuffer.Handle);
    Device.DestroyBuffer(SkinningObjectBuffer.Handle);
    for (const PSkinnedObject& Object : SkinnedObjects)
    {
        DestroySkinnedBuffers(Object);
    }
    for (const PRenderMaterial& Material : Materials)
    {
        if (Material.Buffer.IsValid())
        {
            Device.DestroyBuffer(Material.Buffer);
        }
    }
}

const uint32* PRenderer::GetDefaultTextures() const
{
    return DefaultTextures;
}

uint32 PRenderer::GetDfgTableIndex() const
{
    return DfgTableIndex;
}

void PRenderer::RegisterShadingModel(PStringView Name, PStringView VirtualPath)
{
    ++RegistrationCount;
    for (PShadingModel& Model : ShadingModels)
    {
        if (Model.Name == Name)
        {
            Model.VirtualPath = PString(VirtualPath);
            return;
        }
    }
    ShadingModels.Add({PString(Name), PString(VirtualPath)});
}

const PArray<PShadingModel>& PRenderer::GetShadingModels() const
{
    return ShadingModels;
}

bool PRenderer::HasShadingModel(const PString& Name) const
{
    return FindShadingModel(Name) != nullptr;
}

PMeshPassHandle PRenderer::RegisterMeshPass(const PMeshPassDesc& Desc)
{
    PE_ASSERT(!Desc.Name.IsNone() && !Desc.ShaderPath.IsEmpty());
    for (const PMeshPass& Pass : MeshPasses)
    {
        PE_ASSERT(Pass.Desc.Name != Desc.Name);
    }

    ++RegistrationCount;
    PShaderDesc VertexShader;
    VertexShader.VirtualPath = Desc.ShaderPath;
    VertexShader.EntryPoint = "VertexMain";
    VertexShader.Stage = PShaderStage::Vertex;
    const int32 Index = MeshPasses.Add(
        {Desc, ShaderLibrary.Load(VertexShader), PName(PStringView(PString::Format("Draw {}", Desc.Name)))});
    return {static_cast<uint32>(Index)};
}

PMeshPassHandle PRenderer::GetOpaquePass() const
{
    return OpaquePass;
}

PMeshPassHandle PRenderer::GetTranslucentPass() const
{
    return TranslucentPass;
}

void PRenderer::Extract(const PScene& Scene)
{
    ++ExtractNumber;
    CullResultCount = 0;
    std::swap(SkinnedObjects, PrevSkinnedObjects);
    SkinnedObjects.Clear();
    SkinMatrices.Clear();
    MorphWeights.Clear();
    const uint32 ShaderVersion = ShaderLibrary.GetShader(SkinningShader).GetVersion();
    if (ShaderVersion != SkinningShaderVersion)
    {
        SkinningShaderVersion = ShaderVersion;
        for (PSkinnedObject& Object : PrevSkinnedObjects)
        {
            Object.bNeedsSkinning = true;
        }
    }
    for (PSurfaceShader& Shader : SurfaceShaders)
    {
        Shader.bUsed = false;
    }
    DefaultMaterial = AssetManager.FindMaterial(PEngineAssets::DefaultMaterial);
    PE_ASSERT(DefaultMaterial.IsValid());
    AssetRevision = AssetManager.GetRevision();
    const int32 LastObjectCount = ObjectCount;
    ObjectCount = 0;
    KeptObjectCount = 0;
    int32 DrawCount = 0;
    bool bDrawsChanged = false;

    Scene.ForEachComponent<PMeshComponent>(
        [this, &Scene, &DrawCount, &bDrawsChanged](PEntityHandle Entity, const PMeshComponent& Component)
        {
            if (!Component.Mesh.IsValid())
            {
                return;
            }
            PObjectRecord& Record = GetRecord(Entity);
            const PMeshAssetHandle Mesh = FindMesh(Record, Component.Mesh);
            if (!Mesh.IsValid())
            {
                return;
            }
            const bool bKept = WasDrawn(Record) && Record.FirstDraw == DrawCount;
            const int32 LastSkinIndex = Record.SkinIndex;
            const bool bLastMirrored = Record.bMirrored;
            const int32 SkinIndex = AddSkinnedObject(Scene, Record, Mesh);
            UpdateObject(Record, Scene.GetWorldMatrix(Entity), SkinIndex);
            const PArray<PRenderSection>& Sections = FindSections(Record, Component.Materials);
            if (bKept && !Record.bNewSections && SkinIndex == LastSkinIndex && Record.bMirrored == bLastMirrored)
            {
                DrawCount += Record.DrawCount;
                return;
            }
            bDrawsChanged = true;
            Record.bNewSections = false;
            Record.FirstDraw = DrawCount;
            Record.DrawCount = Sections.Num();
            DrawCount += Sections.Num();
            if (ObjectDraws.Num() < DrawCount)
            {
                ObjectDraws.SetNum(DrawCount);
            }
            int32 DrawIndex = Record.FirstDraw;
            for (const PRenderSection& Section : Sections)
            {
                ObjectDraws[DrawIndex++] = {
                    Record.ObjectIndex,
                    Mesh,
                    Section.FirstIndex,
                    Section.IndexCount,
                    Section.Material,
                    Section.BlendMode,
                    Record.bMirrored,
                    SkinIndex};
            }
        });
    if (KeptObjectCount != LastObjectCount)
    {
        RemoveOldObjects();
    }
    if (ObjectDraws.Num() != DrawCount)
    {
        ObjectDraws.SetNum(DrawCount);
        bDrawsChanged = true;
    }
    if (bDrawsChanged)
    {
        for (const PMaterialAssetHandle Material : UsedMaterials)
        {
            Materials[static_cast<int32>(Material.Index)].bUsed = false;
        }
        UsedMaterials.Clear();
        for (const PRenderDraw& Draw : ObjectDraws)
        {
            UseMaterial(Draw.Material);
        }
        SortDraws();
    }
    else
    {
        for (const PMaterialAssetHandle Material : UsedMaterials)
        {
            UpdateMaterial(Material);
        }
    }
    for (const PSkinnedObject& Object : PrevSkinnedObjects)
    {
        DestroySkinnedBuffers(Object);
    }
    PrevSkinnedObjects.Clear();
    if (!Draws.IsEmpty())
    {
        // It replaces the materials that cannot be drawn.
        UseMaterial(DefaultMaterial);
    }
    ReleaseUnusedShaders();
    ExtractLights(Scene);
}

void PRenderer::Upload(PCommandList& List)
{
    if (GrowFrameBuffer(ObjectBuffer, ObjectData.Num()))
    {
        FirstChangedObject = 0;
        EndChangedObject = ObjectData.Num();
    }
    UploadFrameBuffer(List, ObjectBuffer, ObjectData.GetData(), FirstChangedObject, EndChangedObject);
    FirstChangedObject = 0;
    EndChangedObject = 0;
    UploadFrameBuffer(List, LightBuffer, LightData);
    UploadFrameBuffer(List, SkinMatrixBuffer, SkinMatrices);
    UploadFrameBuffer(List, MorphWeightBuffer, MorphWeights);
    MakeSkinningObjects();
    UploadFrameBuffer(List, SkinningObjectBuffer, SkinningObjects);
    for (const PMaterialAssetHandle Material : UsedMaterials)
    {
        UploadMaterial(List, Material);
    }
}

void PRenderer::Skin(PRenderGraphContext& Context)
{
    PCommandList& List = Context.GetCommandList();
    PSkinningConstants Constants;
    Constants.ObjectBufferIndex = Device.GetBuffer(SkinningObjectBuffer.Handle).GetShaderResourceIndex();
    for (int32 Index = 0; Index < SkinnedObjects.Num(); ++Index)
    {
        PSkinnedObject& Object = SkinnedObjects[Index];
        if (!Object.bNeedsSkinning)
        {
            continue;
        }
        Object.bMoved = Object.bWritten;
        Object.bWritten = true;
        Object.PositionIndex = 1 - Object.PositionIndex;
        Constants.ObjectIndex = static_cast<uint32>(Index);
        List.SetDrawConstants(Constants);
        List.Dispatch((Object.VertexCount + SkinningGroupSize - 1) / SkinningGroupSize, 1);
    }

    // After all of them, so that they can run at the same time.
    for (PSkinnedObject& Object : SkinnedObjects)
    {
        if (Object.bNeedsSkinning)
        {
            List.FinishBufferWrites(Object.Positions[Object.PositionIndex]);
            List.FinishBufferWrites(Object.Normals);
            Object.bNeedsSkinning = false;
        }
    }
}

bool PRenderer::NeedsSkinning() const
{
    return !SkinMatrices.IsEmpty() || !MorphWeights.IsEmpty();
}

PShaderHandle PRenderer::GetSkinningShader() const
{
    return SkinningShader;
}

void PRenderer::Draw(PRenderGraphContext& Context, const PMeshDrawArgs& Args)
{
    PE_ASSERT(Args.Pass.IsValid());
    const int32 PassIndex = static_cast<int32>(Args.Pass.Index);
    const PMeshPass& Pass = MeshPasses[PassIndex];
    PE_ASSERT(Pass.Desc.PixelShader == PMeshPassPixelShader::Always || Context.GetColorCount() == 0);
    const PCpuScope CpuScope(Pass.DrawName);
    FindDraws(Args);
    if (DrawKeys.IsEmpty())
    {
        return;
    }

    ++DrawNumber;
    PGraphicsPipelineKey Key;
    Key.VertexShader = Pass.VertexShader;
    Key.VertexLayout = PMeshAsset::GetVertexLayout();
    Key.bDepthTest = Pass.Desc.bDepthTest;
    Key.bDepthWrite = Pass.Desc.bDepthWrite;
    Key.DepthCompare = Pass.Desc.DepthCompare;
    Key.DepthBias = Pass.Desc.DepthBias;
    Key.SlopeScaledDepthBias = Pass.Desc.SlopeScaledDepthBias;
    Key.bDepthClip = Pass.Desc.bDepthClip;
    Key.Blend = Pass.Desc.Blend;
    Context.SetTargetFormats(Key);

    PCommandList& List = Context.GetCommandList();
    PMeshPassConstants Constants = {};
    Constants.ObjectBufferIndex = Device.GetBuffer(ObjectBuffer.Handle).GetShaderResourceIndex();
    std::copy(std::begin(Args.PassConstants), std::end(Args.PassConstants), Constants.PassConstants);
    PPipelineHandle BoundPipeline;
    PMeshAssetHandle BoundMesh;
    int32 BoundSkinIndex = IndexNone;
    for (const uint64 DrawKey : DrawKeys)
    {
        const PRenderDraw& Draw = Draws[static_cast<int32>(DrawKey & 0xFFFFFFFF)];
        if (Draw.SkinIndex != IndexNone && !SkinnedObjects[Draw.SkinIndex].bWritten)
        {
            continue;
        }
        const PRenderMaterial* Material = &Materials[static_cast<int32>(Draw.Material.Index)];
        PPipelineHandle Pipeline = FindPipeline(*Material, PassIndex, Draw.bMirrored, Key);
        if (!Pipeline.IsValid())
        {
            Material = &Materials[static_cast<int32>(DefaultMaterial.Index)];
            Pipeline = FindPipeline(*Material, PassIndex, Draw.bMirrored, Key);
            if (!Pipeline.IsValid())
            {
                continue;
            }
        }
        if (Pipeline != BoundPipeline)
        {
            List.SetPipeline(Pipeline);
            BoundPipeline = Pipeline;
        }

        if (Draw.Mesh != BoundMesh || Draw.SkinIndex != BoundSkinIndex)
        {
            SetVertexBuffers(List, Draw);
            BoundMesh = Draw.Mesh;
            BoundSkinIndex = Draw.SkinIndex;
        }

        Constants.ObjectIndex = static_cast<uint32>(Draw.ObjectIndex);
        Constants.ParameterIndex = Material->ParameterIndex;
        Constants.AlphaCutoff = Material->AlphaCutoff;
        Constants.bMirrored = Draw.bMirrored ? 1 : 0;
        List.SetGraphicsDrawConstants(Constants);
        List.DrawIndexed(static_cast<int32>(Draw.IndexCount), 1, static_cast<int32>(Draw.FirstIndex));
    }
}

void PRenderer::DrawOpaque(PRenderGraphContext& Context, const PMatrix& WorldToClip)
{
    PMeshDrawArgs Args;
    Args.Pass = OpaquePass;
    Args.bCull = true;
    Args.CullWorldToClip = WorldToClip;
    Draw(Context, Args);
    CulledObjectCount = LastCulledCount;
}

void PRenderer::DrawTranslucent(PRenderGraphContext& Context, const PMatrix& WorldToClip, const PVector3& ViewOrigin)
{
    PMeshDrawArgs Args;
    Args.Pass = TranslucentPass;
    Args.bSortBackToFront = true;
    Args.ViewOrigin = ViewOrigin;
    Args.bCull = true;
    Args.CullWorldToClip = WorldToClip;
    Draw(Context, Args);
    CulledObjectCount = LastCulledCount;
}

void PRenderer::SetFrustumCulling(bool bEnabled)
{
    bFrustumCulling = bEnabled;
}

bool PRenderer::IsFrustumCulling() const
{
    return bFrustumCulling;
}

int32 PRenderer::GetCulledObjectCount() const
{
    return CulledObjectCount;
}

int32 PRenderer::GetObjectCount() const
{
    return ObjectCount;
}

int32 PRenderer::GetDrawCount() const
{
    return Draws.Num();
}

int32 PRenderer::GetSkinnedObjectCount() const
{
    return SkinnedObjects.Num();
}

int32 PRenderer::GetMorphedObjectCount() const
{
    int32 Count = 0;
    for (const PSkinnedObject& Object : SkinnedObjects)
    {
        Count += Object.Weights.IsEmpty() ? 0 : 1;
    }
    return Count;
}

int32 PRenderer::GetSkinnedVertexCount() const
{
    int32 Count = 0;
    for (const PSkinnedObject& Object : SkinnedObjects)
    {
        Count += Object.VertexCount;
    }
    return Count;
}

const PArray<PEntityHandle>& PRenderer::GetObjectEntities() const
{
    return ObjectEntities;
}

int32 PRenderer::GetLightCount() const
{
    return LightData.Num();
}

int32 PRenderer::GetDirectionalLightCount() const
{
    return DirectionalLightCount;
}

int32 PRenderer::FindLightIndex(PEntityHandle Entity) const
{
    return LightEntities.IndexOf(Entity);
}

const PVector3& PRenderer::GetAmbientColor() const
{
    return AmbientColor;
}

uint32 PRenderer::GetLightBufferIndex() const
{
    return Device.GetBuffer(LightBuffer.Handle).GetShaderResourceIndex();
}

const PShader* PRenderer::FindSurfaceShader(const PString& SurfacePath) const
{
    const PShader* Found = nullptr;
    for (const PSurfaceShader& SurfaceShader : SurfaceShaders)
    {
        if (!SurfaceShader.bShaderLoaded || !(SurfaceShader.SurfacePath == SurfacePath) ||
            !(PStringView(SurfaceShader.PassShaderPath) == EngineShaderPath))
        {
            continue;
        }
        const PShader& Shader = ShaderLibrary.GetShader(SurfaceShader.PixelShader);
        if (Shader.HasBytecode())
        {
            return &Shader;
        }

        // Another one can be compiled, if the error is in the shading model.
        Found = &Shader;
    }
    return Found;
}

bool PRenderer::UsesMesh(const PGuid& Mesh) const
{
    const PMeshAssetHandle Handle = AssetManager.FindMesh(Mesh);
    for (const PRenderDraw& Draw : Draws)
    {
        if (Draw.Mesh == Handle)
        {
            return true;
        }
    }
    return false;
}

bool PRenderer::UsesTexture(const PGuid& Texture) const
{
    for (const PMaterialAssetHandle Material : UsedMaterials)
    {
        for (const PMaterialValue& Value : AssetManager.GetMaterial(Material).Values)
        {
            if (Value.Texture.Guid == Texture)
            {
                return true;
            }
        }
    }
    return false;
}

bool PRenderer::AreShadersReady() const
{
    for (const PMeshPass& Pass : MeshPasses)
    {
        if (ShaderLibrary.GetShader(Pass.VertexShader).IsCompiling())
        {
            return false;
        }
    }
    if (NeedsSkinning() && ShaderLibrary.GetShader(SkinningShader).IsCompiling())
    {
        return false;
    }
    for (const PSurfaceShader& Shader : SurfaceShaders)
    {
        if (Shader.bUsed && Shader.PixelShader.IsValid() && ShaderLibrary.GetShader(Shader.PixelShader).IsCompiling())
        {
            return false;
        }
    }
    return true;
}

bool PRenderer::IsSurfaceShader(const PShaderDesc& Desc)
{
    for (const PShaderDefine& Define : Desc.Defines)
    {
        if (PStringView(Define.Name) == SurfaceFileDefine)
        {
            return true;
        }
    }
    return false;
}

PRenderer::PObjectRecord& PRenderer::GetRecord(PEntityHandle Entity)
{
    const int32 RecordIndex = static_cast<int32>(Entity.Index);
    if (RecordIndex >= ObjectRecords.Num())
    {
        ObjectRecords.SetNum(RecordIndex + 1);
    }
    PObjectRecord& Record = ObjectRecords[RecordIndex];
    if (Record.Entity != Entity)
    {
        Record = PObjectRecord();
        Record.Entity = Entity;
    }
    return Record;
}

bool PRenderer::WasDrawn(const PObjectRecord& Record) const
{
    return Record.ExtractNumber != 0 && Record.ExtractNumber + 1 == ExtractNumber;
}

PMeshAssetHandle PRenderer::FindMesh(PObjectRecord& Record, const PGuid& Guid)
{
    if (Record.MeshGuid != Guid || Record.AssetRevision != AssetRevision)
    {
        const PMeshAssetHandle Mesh = AssetManager.LoadMesh(Guid);
        if (!Mesh.IsValid())
        {
            return {};
        }
        Record.MeshGuid = Guid;
        Record.Mesh = Mesh;
        Record.AssetRevision = AssetRevision;
        Record.Sections.Clear();
        Record.bNewSections = true;
        Record.bNewBounds = true;
    }
    return Record.Mesh;
}

const PArray<PRenderer::PRenderSection>&
PRenderer::FindSections(PObjectRecord& Record, const PArray<PMaterialOverride>& Overrides)
{
    if (!Overrides.IsEmpty())
    {
        if (Record.Sections.IsEmpty() || Record.Overrides != Overrides)
        {
            Record.Overrides = Overrides;
            MakeSections(Record.Sections, Record.Mesh, Overrides);
            Record.bNewSections = true;
        }
        Record.bNewSections |= !Record.bOwnSections;
        Record.bOwnSections = true;
        return Record.Sections;
    }
    Record.bNewSections |= Record.bOwnSections;
    Record.bOwnSections = false;

    const int32 Index = static_cast<int32>(Record.Mesh.Index);
    if (Index >= Meshes.Num())
    {
        Meshes.SetNum(Index + 1);
    }
    PRenderMesh& Mesh = Meshes[Index];
    if (Mesh.Mesh != Record.Mesh || Mesh.AssetRevision != AssetRevision)
    {
        Mesh.Mesh = Record.Mesh;
        Mesh.AssetRevision = AssetRevision;
        MakeSections(Mesh.Sections, Record.Mesh, Overrides);
        Record.bNewSections = true;
    }
    return Mesh.Sections;
}

void PRenderer::MakeSections(
    PArray<PRenderSection>& Sections, PMeshAssetHandle Mesh, const PArray<PMaterialOverride>& Overrides)
{
    Sections.Clear();
    for (const PMeshSection& Section : AssetManager.GetMesh(Mesh).Sections)
    {
        const PMaterialAssetHandle Material = FindMaterial(Overrides, Section);
        const PMeshPassMaterials BlendMode = GetFlag(AssetManager.GetMaterial(Material).BlendMode);
        Sections.Add({Section.FirstIndex, Section.IndexCount, Material, BlendMode});
    }
}

void PRenderer::UpdateObject(PObjectRecord& Record, const PMatrix& ObjectToWorld, int32 SkinIndex)
{
    const bool bNew = !WasDrawn(Record);
    if (bNew)
    {
        if (FreeObjectIndices.IsEmpty())
        {
            FreeObjectIndices.Add(ObjectData.Num());
            ObjectData.Emplace();
            ObjectBounds.Emplace();
            ObjectEntities.Emplace();
        }
        Record.ObjectIndex = FreeObjectIndices.Pop();
        ObjectEntities[Record.ObjectIndex] = Record.Entity;
    }
    ++ObjectCount;
    KeptObjectCount += bNew ? 0 : 1;
    Record.ExtractNumber = ExtractNumber;
    const bool bSkinChanged = (Record.SkinIndex == IndexNone) != (SkinIndex == IndexNone);
    Record.SkinIndex = SkinIndex;

    PObjectData& Object = ObjectData[Record.ObjectIndex];
    const bool bMoved = !bNew && Object.ObjectToWorld != ObjectToWorld;
    if (bNew || bMoved)
    {
        const PMatrix PrevObjectToWorld = bNew ? ObjectToWorld : Object.ObjectToWorld;
        Object = PObjectData::Make(ObjectToWorld);
        Object.PrevObjectToWorld = PrevObjectToWorld;
        Record.bMirrored = PObjectData::IsMirrored(ObjectToWorld);
    }
    if (bNew || bMoved || bSkinChanged || Record.bNewBounds)
    {
        UpdateBounds(Record);
    }
    else if (Record.bMoved)
    {
        Object.PrevObjectToWorld = Object.ObjectToWorld;
    }
    else
    {
        return;
    }
    Record.bMoved = bMoved;
    const bool bFirst = FirstChangedObject == EndChangedObject;
    FirstChangedObject = bFirst ? Record.ObjectIndex : PMath::Min(FirstChangedObject, Record.ObjectIndex);
    EndChangedObject = PMath::Max(EndChangedObject, Record.ObjectIndex + 1);
}

void PRenderer::UpdateBounds(PObjectRecord& Record)
{
    Record.bNewBounds = false;
    PObjectBounds& Bounds = ObjectBounds[Record.ObjectIndex];
    if (Record.SkinIndex != IndexNone)
    {
        // The bounds of the mesh are the ones of its bind pose without morphs.
        Bounds.Extent = {-1.0f, 0.0f, 0.0f};
        return;
    }
    const PMeshAsset& Mesh = AssetManager.GetMesh(Record.Mesh);
    const PMatrix& ObjectToWorld = ObjectData[Record.ObjectIndex].ObjectToWorld;
    const PVector3 Extent = (Mesh.BoundsMax - Mesh.BoundsMin) * 0.5f;
    Bounds.Center = ObjectToWorld.TransformPosition((Mesh.BoundsMin + Mesh.BoundsMax) * 0.5f);
    float* const WorldExtent[3] = {&Bounds.Extent.X, &Bounds.Extent.Y, &Bounds.Extent.Z};
    for (int32 Column = 0; Column < 3; ++Column)
    {
        *WorldExtent[Column] = PMath::Abs(ObjectToWorld.M[0][Column]) * Extent.X +
                               PMath::Abs(ObjectToWorld.M[1][Column]) * Extent.Y +
                               PMath::Abs(ObjectToWorld.M[2][Column]) * Extent.Z;
    }
}

void PRenderer::RemoveOldObjects()
{
    for (int32 Index = 0; Index < ObjectEntities.Num(); ++Index)
    {
        PEntityHandle& Entity = ObjectEntities[Index];
        if (!Entity.IsValid())
        {
            continue;
        }

        // The record can be the one of a newer entity.
        const PObjectRecord& Record = ObjectRecords[static_cast<int32>(Entity.Index)];
        if (Record.Entity != Entity || Record.ExtractNumber != ExtractNumber)
        {
            Entity = PEntityHandle();
            FreeObjectIndices.Add(Index);
        }
    }
}

int32 PRenderer::AddSkinnedObject(const PScene& Scene, PObjectRecord& Record, PMeshAssetHandle MeshHandle)
{
    const PMeshAsset& Mesh = AssetManager.GetMesh(MeshHandle);
    const PArray<PMatrix>* Matrices = FindSkinMatrices(Scene, Record, Mesh);
    const PArray<float>* Weights = FindMorphWeights(Scene, Record.Entity, Mesh);
    if (!Matrices && !Weights)
    {
        return IndexNone;
    }

    PSkinnedObject Object;
    if (WasDrawn(Record) && Record.SkinIndex != IndexNone)
    {
        // Leaves nothing to destroy.
        Object = std::exchange(PrevSkinnedObjects[Record.SkinIndex], PSkinnedObject());
    }
    if (Object.Source != Mesh.VertexBuffers[0])
    {
        DestroySkinnedBuffers(Object);
        Object = PSkinnedObject();
        CreateSkinnedBuffers(Object, Mesh, Scene.GetName(Record.Entity));
    }
    Object.Mesh = MeshHandle;
    Object.bMoved = false;
    const bool bNewMatrices = UpdatePose(Object.Matrices, Matrices);
    const bool bNewWeights = UpdatePose(Object.Weights, Weights);
    Object.bNeedsSkinning |= bNewMatrices || bNewWeights;
    if (Object.bNeedsSkinning)
    {
        Object.FirstMatrix = SkinMatrices.Num();
        SkinMatrices.Append(Object.Matrices);
        Object.FirstWeight = MorphWeights.Num();
        MorphWeights.Append(Object.Weights);
    }
    return SkinnedObjects.Add(std::move(Object));
}

const PArray<PMatrix>* PRenderer::FindSkinMatrices(const PScene& Scene, PObjectRecord& Record, const PMeshAsset& Mesh)
{
    const PSkeletonComponent* Component = Scene.FindComponent<PSkeletonComponent>(Record.Entity);
    if (!Component || !Component->Skeleton.IsValid() || !Mesh.SkinBuffer.IsValid())
    {
        return nullptr;
    }
    const PSkeletonAssetHandle SkeletonHandle = AssetManager.LoadSkeleton(Component->Skeleton);
    if (!SkeletonHandle.IsValid())
    {
        return nullptr;
    }
    const PSkeletonAsset& Skeleton = AssetManager.GetSkeleton(SkeletonHandle);
    const int32 BoneCount = Skeleton.Data.Bones.Num();
    if (BoneCount < Mesh.BoneCount)
    {
        if (Record.ReportedSkin != Mesh.SkinBuffer || Record.ReportedSkeleton != SkeletonHandle)
        {
            Record.ReportedSkin = Mesh.SkinBuffer;
            Record.ReportedSkeleton = SkeletonHandle;
            const auto GetPath = [this](const PGuid& Guid)
            {
                const PAssetInfo* Info = AssetManager.GetRegistry().Find(Guid);
                return Info ? Info->VirtualPath : Guid.ToString();
            };
            PE_LOG(
                LogRenderer,
                Error,
                "{}: The mesh {} needs {} bones, but the skeleton {} has {}. It is drawn without bones",
                Scene.GetName(Record.Entity),
                GetPath(Mesh.Guid),
                Mesh.BoneCount,
                GetPath(Skeleton.Guid),
                BoneCount);
        }
        return nullptr;
    }
    Record.ReportedSkin = PBufferHandle();
    return Component->SkinMatrices.Num() == BoneCount ? &Component->SkinMatrices : &Skeleton.ReferenceSkinMatrices;
}

const PArray<float>* PRenderer::FindMorphWeights(const PScene& Scene, PEntityHandle Entity, const PMeshAsset& Mesh)
{
    const PMorphComponent* Component = Mesh.MorphTargetCount > 0 ? Scene.FindComponent<PMorphComponent>(Entity)
                                                                 : nullptr;
    const bool bOwn = Component && Component->Weights.Num() == Mesh.MorphTargetCount;
    const PArray<float>& Weights = bOwn ? Component->Weights : Mesh.DefaultMorphWeights;
    const bool bMoved = std::any_of(
        Weights.Begin(),
        Weights.End(),
        [](float Weight)
        {
            return Weight != 0.0f;
        });
    return bMoved ? &Weights : nullptr;
}

void PRenderer::MakeSkinningObjects()
{
    SkinningObjects.Clear();
    if (!NeedsSkinning())
    {
        return;
    }
    for (const PSkinnedObject& Object : SkinnedObjects)
    {
        const PMeshAsset& Mesh = AssetManager.GetMesh(Object.Mesh);
        PSkinningObject& Item = SkinningObjects.Emplace();
        Item.PositionBuffer = Device.GetBuffer(Mesh.VertexBuffers[0]).GetShaderResourceIndex();
        Item.NormalBuffer = Device.GetBuffer(Mesh.VertexBuffers[1]).GetShaderResourceIndex();
        Item.SkinBuffer = PDevice::InvalidDescriptorIndex;
        if (!Object.Matrices.IsEmpty())
        {
            Item.SkinBuffer = Device.GetBuffer(Mesh.SkinBuffer).GetShaderResourceIndex();
            Item.MatrixBuffer = Device.GetBuffer(SkinMatrixBuffer.Handle).GetShaderResourceIndex();
            Item.FirstMatrix = static_cast<uint32>(Object.FirstMatrix);
        }
        if (!Object.Weights.IsEmpty())
        {
            Item.MorphBuffer = Device.GetBuffer(Mesh.MorphBuffer).GetShaderResourceIndex();
            Item.WeightBuffer = Device.GetBuffer(MorphWeightBuffer.Handle).GetShaderResourceIndex();
            Item.FirstWeight = static_cast<uint32>(Object.FirstWeight);
            Item.WeightCount = static_cast<uint32>(Mesh.MorphTargetCount);
        }

        // The one that Skin() makes the current one.
        const PBufferHandle OutPositions = Object.Positions[1 - Object.PositionIndex];
        Item.OutPositionBuffer = Device.GetBuffer(OutPositions).GetUnorderedAccessIndex();
        Item.OutNormalBuffer = Device.GetBuffer(Object.Normals).GetUnorderedAccessIndex();
        Item.VertexCount = static_cast<uint32>(Object.VertexCount);
    }
}

void PRenderer::CreateSkinnedBuffers(PSkinnedObject& Object, const PMeshAsset& Mesh, PStringView Name)
{
    Object.Source = Mesh.VertexBuffers[0];
    Object.VertexCount = Mesh.VertexCount;
    PBufferDesc Desc;
    Desc.Usage = PBufferUsage::ShaderResource | PBufferUsage::UnorderedAccess;
    Desc.Stride = PMeshStreams::Strides[0];
    Desc.Size = static_cast<uint64>(Mesh.VertexCount) * Desc.Stride;
    for (PBufferHandle& Positions : Object.Positions)
    {
        Positions = Device.CreateBuffer(Desc, PString::Format("{} Skinned Positions", Name));
    }
    Desc.Stride = PMeshStreams::Strides[1];
    Desc.Size = static_cast<uint64>(Mesh.VertexCount) * Desc.Stride;
    Object.Normals = Device.CreateBuffer(Desc, PString::Format("{} Skinned Normals", Name));
}

void PRenderer::DestroySkinnedBuffers(const PSkinnedObject& Object)
{
    if (Object.Normals.IsValid())
    {
        Device.DestroyBuffer(Object.Positions[0]);
        Device.DestroyBuffer(Object.Positions[1]);
        Device.DestroyBuffer(Object.Normals);
    }
}

void PRenderer::SortDraws()
{
    // A number that does not fit is cut, which only leaves some draws apart.
    constexpr uint64 SkinBits = 24;
    constexpr uint64 MeshBits = 16;
    constexpr uint64 MaterialBits = 23;
    constexpr uint64 MeshShift = SkinBits;
    constexpr uint64 MaterialShift = MeshShift + MeshBits;
    constexpr uint64 MirroredShift = MaterialShift + MaterialBits;
    const auto Cut = [](uint64 Value, uint64 Bits)
    {
        return Value & ((1ull << Bits) - 1);
    };

    DrawOrder.SetNum(ObjectDraws.Num());
    bool bSorted = true;
    uint64 LastKey = 0;
    uint64 ChangedBits = 0;
    for (int32 Index = 0; Index < ObjectDraws.Num(); ++Index)
    {
        const PRenderDraw& Draw = ObjectDraws[Index];
        const uint64 Mirrored = Draw.bMirrored ? 1 : 0;
        const uint64 Key = Mirrored << MirroredShift | Cut(Draw.Material.Index, MaterialBits) << MaterialShift |
                           Cut(Draw.Mesh.Index, MeshBits) << MeshShift |
                           Cut(static_cast<uint64>(Draw.SkinIndex + 1), SkinBits);
        bSorted &= Key >= LastKey;
        LastKey = Key;
        DrawOrder[Index] = {Key, Index};
        ChangedBits |= Key ^ DrawOrder[0].Key;
    }
    if (bSorted)
    {
        Draws = ObjectDraws;
        return;
    }

    // Keeps the order of equal keys, and takes time in proportion to the draws, for the few digits that differ.
    constexpr uint64 DigitBits = 8;
    constexpr int32 DigitCount = 1 << DigitBits;
    NextDrawOrder.SetNum(ObjectDraws.Num());
    for (uint64 Shift = 0; Shift < sizeof(uint64) * 8; Shift += DigitBits)
    {
        if (Cut(ChangedBits >> Shift, DigitBits) == 0)
        {
            continue;
        }
        int32 Starts[DigitCount + 1] = {};
        for (const PDrawOrder& Order : DrawOrder)
        {
            ++Starts[Cut(Order.Key >> Shift, DigitBits) + 1];
        }
        for (int32 Digit = 0; Digit < DigitCount; ++Digit)
        {
            Starts[Digit + 1] += Starts[Digit];
        }
        for (const PDrawOrder& Order : DrawOrder)
        {
            NextDrawOrder[Starts[Cut(Order.Key >> Shift, DigitBits)]++] = Order;
        }
        std::swap(DrawOrder, NextDrawOrder);
    }

    Draws.SetNum(ObjectDraws.Num());
    for (int32 Index = 0; Index < ObjectDraws.Num(); ++Index)
    {
        Draws[Index] = ObjectDraws[DrawOrder[Index].Index];
    }
}

void PRenderer::SetVertexBuffers(PCommandList& List, const PRenderDraw& Draw) const
{
    const PMeshAsset& Mesh = AssetManager.GetMesh(Draw.Mesh);
    PBufferHandle Positions = Mesh.VertexBuffers[0];
    PBufferHandle PrevPositions = Positions;
    PBufferHandle Normals = Mesh.VertexBuffers[1];
    if (Draw.SkinIndex != IndexNone)
    {
        const PSkinnedObject& Object = SkinnedObjects[Draw.SkinIndex];
        Positions = Object.Positions[Object.PositionIndex];
        PrevPositions = Object.bMoved ? Object.Positions[1 - Object.PositionIndex] : Positions;
        Normals = Object.Normals;
    }
    List.SetVertexBuffer(0, Positions);
    List.SetVertexBuffer(1, Normals);
    List.SetVertexBuffer(2, Mesh.VertexBuffers[2]);
    List.SetVertexBuffer(PMeshAsset::PrevPositionStream, PrevPositions);
    List.SetIndexBuffer(Mesh.IndexBuffer);
}

void PRenderer::ExtractLights(const PScene& Scene)
{
    LightData.Clear();
    LightEntities.Clear();
    Scene.ForEachComponent<PDirectionalLightComponent>(
        [this, &Scene](PEntityHandle Entity, const PDirectionalLightComponent& Light)
        {
            if (Light.Illuminance > 0.0f)
            {
                LightData.Add(PLightData::Make(Light, Scene.GetWorldMatrix(Entity)));
                LightEntities.Add(Entity);
            }
        });
    DirectionalLightCount = LightData.Num();
    const auto AddLocalLight = [this, &Scene](PEntityHandle Entity, const auto& Light)
    {
        if (Light.Intensity > 0.0f && Light.Range > 0.0f)
        {
            LightData.Add(PLightData::Make(Light, Scene.GetWorldMatrix(Entity)));
            LightEntities.Add(Entity);
        }
    };
    Scene.ForEachComponent<PPointLightComponent>(AddLocalLight);
    Scene.ForEachComponent<PSpotLightComponent>(AddLocalLight);

    AmbientColor = PVector3::Zero;
    Scene.ForEachComponent<PAmbientLightComponent>(
        [this](PEntityHandle, const PAmbientLightComponent& Light)
        {
            if (Light.Luminance > 0.0f)
            {
                AmbientColor += PVector3(Light.Color.R, Light.Color.G, Light.Color.B) * Light.Luminance;
            }
        });
}

void PRenderer::CreateFrameBuffer(PFrameBuffer& Buffer, int32 Capacity)
{
    PBufferDesc Desc;
    Desc.Size = static_cast<uint64>(Capacity) * Buffer.Stride;
    Desc.Stride = Buffer.Stride;
    Desc.Usage = PBufferUsage::ShaderResource;
    Buffer.Handle = Device.CreateBuffer(Desc, Buffer.Name);
    Buffer.Capacity = Capacity;
}

bool PRenderer::GrowFrameBuffer(PFrameBuffer& Buffer, int32 Count)
{
    if (Count <= Buffer.Capacity)
    {
        return false;
    }
    int32 Capacity = Buffer.Capacity;
    while (Capacity < Count)
    {
        Capacity *= 2;
    }
    Device.DestroyBuffer(Buffer.Handle);
    CreateFrameBuffer(Buffer, Capacity);
    return true;
}

void PRenderer::UploadFrameBuffer(
    PCommandList& List, const PFrameBuffer& Buffer, const void* Data, int32 First, int32 End)
{
    // A larger upload would create its own upload buffer every frame.
    const int32 MaxUploadCount = static_cast<int32>(PDevice::UploadPageSize / Buffer.Stride);
    const uint8* Bytes = static_cast<const uint8*>(Data);
    for (; First < End; First += MaxUploadCount)
    {
        const uint64 Offset = static_cast<uint64>(First) * Buffer.Stride;
        const uint64 Size = static_cast<uint64>(PMath::Min(End - First, MaxUploadCount)) * Buffer.Stride;
        List.UploadBuffer(Buffer.Handle, Offset, Bytes + Offset, Size);
    }
}

PMaterialAssetHandle PRenderer::FindMaterial(const PArray<PMaterialOverride>& Overrides, const PMeshSection& Section)
{
    for (const PMaterialOverride& Override : Overrides)
    {
        if (Override.Slot == Section.MaterialSlot)
        {
            const PMaterialAssetHandle Material = LoadMaterial(Override.Material);
            if (Material.IsValid())
            {
                return Material;
            }
            break;
        }
    }
    const PMaterialAssetHandle Material = LoadMaterial(Section.Material.Guid);
    return Material.IsValid() ? Material : DefaultMaterial;
}

PMaterialAssetHandle PRenderer::LoadMaterial(const PGuid& Guid)
{
    return Guid.IsValid() ? AssetManager.LoadMaterial(Guid) : PMaterialAssetHandle();
}

void PRenderer::UseMaterial(PMaterialAssetHandle Handle)
{
    const int32 Index = static_cast<int32>(Handle.Index);
    if (Index >= Materials.Num())
    {
        Materials.SetNum(Index + 1);
    }
    PRenderMaterial& Material = Materials[Index];
    if (Material.bUsed)
    {
        return;
    }
    Material.bUsed = true;
    UsedMaterials.Add(Handle);
    UpdateMaterial(Handle);
}

void PRenderer::UpdateMaterial(PMaterialAssetHandle Handle)
{
    PRenderMaterial& Material = Materials[static_cast<int32>(Handle.Index)];

    // A new one still has the RegistrationCount 0.
    const PMaterialAsset& Asset = AssetManager.GetMaterial(Handle);
    const bool bChanged = Material.ChangeCount != Asset.ChangeCount || Material.RegistrationCount != RegistrationCount;
    if (bChanged)
    {
        FindSurfaceShaders(Material, Asset, Handle == DefaultMaterial);
        Material.ChangeCount = Asset.ChangeCount;
        Material.RegistrationCount = RegistrationCount;
        Material.bUploaded = false;
    }
    for (const int32 ShaderIndex : Material.ShaderIndices)
    {
        if (ShaderIndex != IndexNone)
        {
            UseSurfaceShader(SurfaceShaders[ShaderIndex]);
        }
    }
    if (bChanged || Material.TextureRevision != AssetManager.GetTextureRevision())
    {
        for (const PMaterialValue& Value : Asset.Values)
        {
            if (Value.Texture.Guid.IsValid())
            {
                AssetManager.LoadTexture(Value.Texture.Guid);
            }
        }
        Material.TextureRevision = AssetManager.GetTextureRevision();
        Material.bUploaded = false;
    }
}

void PRenderer::FindSurfaceShaders(PRenderMaterial& Material, const PMaterialAsset& Asset, bool bDefaultMaterial)
{
    const PString& ShadingModelPath = ChooseShadingModel(Material, Asset).VirtualPath;
    Material.ShaderIndices.Clear();
    for (const PMeshPass& Pass : MeshPasses)
    {
        // The default material can replace any other.
        const bool bDrawn = PEnumFlags::HasAny(Pass.Desc.Materials, GetFlag(Asset.BlendMode)) || bDefaultMaterial;
        Material.ShaderIndices.Add(bDrawn ? FindSurfaceShader(Pass.Desc, Asset, ShadingModelPath) : IndexNone);
    }
    const PMeshPassHandle EnginePass = Asset.BlendMode == PBlendMode::Translucent ? TranslucentPass : OpaquePass;
    Material.ParameterShaderIndex = Material.ShaderIndices[static_cast<int32>(EnginePass.Index)];
    Material.AlphaCutoff = Asset.AlphaCutoff;
}

const PShadingModel* PRenderer::FindShadingModel(const PString& Name) const
{
    for (const PShadingModel& Model : ShadingModels)
    {
        if (Model.Name == Name)
        {
            return &Model;
        }
    }
    return nullptr;
}

const PShadingModel& PRenderer::ChooseShadingModel(PRenderMaterial& Material, const PMaterialAsset& Asset) const
{
    if (const PShadingModel* Model = FindShadingModel(Asset.ShadingModel))
    {
        return *Model;
    }
    if (Material.ReportedShadingModel != Asset.Revision + 1)
    {
        Material.ReportedShadingModel = Asset.Revision + 1;
        PE_LOG(
            LogRenderer,
            Warning,
            "The material {}: No shading model is registered as '{}'. Using '{}'",
            Asset.Guid.ToString(),
            Asset.ShadingModel,
            PMaterialData::DefaultShadingModel);
    }
    return *FindShadingModel(PMaterialData::DefaultShadingModel);
}

int32 PRenderer::FindSurfaceShader(
    const PMeshPassDesc& Pass, const PMaterialAsset& Asset, const PString& ShadingModelPath)
{
    const bool bMasked = Asset.BlendMode == PBlendMode::Masked;
    const bool bPixelShader = Pass.PixelShader == PMeshPassPixelShader::Always || bMasked;

    // Without a pixel shader, only the culling is left to differ.
    const PString None;
    const PString Key = PString::Format(
        "{}|{}|{}|{}|{}",
        bPixelShader ? Pass.ShaderPath : None,
        bPixelShader ? Asset.Surface : None,
        bPixelShader && Pass.bShadingModel ? ShadingModelPath : None,
        bPixelShader ? static_cast<int32>(Asset.BlendMode) : 0,
        Asset.bTwoSided);
    if (const int32* Found = SurfaceShaderIndices.Find(Key))
    {
        return *Found;
    }

    PSurfaceShader Shader;
    Shader.bTwoSided = Asset.bTwoSided;
    if (bPixelShader)
    {
        PShaderDesc Desc;
        Desc.VirtualPath = Pass.ShaderPath;
        Desc.EntryPoint = "PixelMain";
        Desc.Stage = PShaderStage::Pixel;
        Desc.Defines.Add({SurfaceFileDefine, PString::Format("\"{}\"", Asset.Surface)});
        if (Pass.bShadingModel)
        {
            Desc.Defines.Add({ShadingModelFileDefine, PString::Format("\"{}\"", ShadingModelPath)});
        }
        if (bMasked)
        {
            Desc.Defines.Add({AlphaMaskDefine, "1"});
        }
        if (Asset.BlendMode == PBlendMode::Translucent)
        {
            Desc.Defines.Add({TranslucentDefine, "1"});
        }
        if (Asset.bTwoSided)
        {
            Desc.Defines.Add({TwoSidedDefine, "1"});
        }
        Shader.PassShaderPath = Pass.ShaderPath;
        Shader.SurfacePath = Asset.Surface;
        Shader.PixelShader = ShaderLibrary.Load(Desc);
        Shader.bShaderLoaded = true;
    }
    const int32 Index = SurfaceShaders.Add(std::move(Shader));
    SurfaceShaderIndices.Add(Key, Index);
    return Index;
}

void PRenderer::UseSurfaceShader(PSurfaceShader& Shader)
{
    Shader.bUsed = true;
    if (!Shader.bShaderLoaded && Shader.PixelShader.IsValid())
    {
        ShaderLibrary.Load(ShaderLibrary.GetShader(Shader.PixelShader).GetDesc());
        Shader.bShaderLoaded = true;
    }
}

void PRenderer::ReleaseUnusedShaders()
{
    for (PSurfaceShader& Shader : SurfaceShaders)
    {
        if (Shader.bShaderLoaded && !Shader.bUsed)
        {
            ShaderLibrary.Release(Shader.PixelShader);
            Shader.bShaderLoaded = false;
        }
    }
}

void PRenderer::UploadMaterial(PCommandList& List, PMaterialAssetHandle Handle)
{
    PRenderMaterial& Material = Materials[static_cast<int32>(Handle.Index)];
    const PMaterialAsset& Asset = AssetManager.GetMaterial(Handle);
    PSurfaceShader& SurfaceShader = SurfaceShaders[Material.ParameterShaderIndex];
    const PShader& Shader = ShaderLibrary.GetShader(SurfaceShader.PixelShader);
    if (Material.bUploaded && Material.ParameterVersion == Shader.GetVersion() &&
        Material.ChangeCount == Asset.ChangeCount && Material.TextureRevision == AssetManager.GetTextureRevision())
    {
        return;
    }
    UpdateParameterHash(SurfaceShader);
    Material.ParameterHash = SurfaceShader.ParameterHash;
    const PShaderReflection& Reflection = Shader.GetReflection();

    MaterialBytes.Clear();
    MaterialBytes.SetNum(static_cast<int32>(Reflection.ParameterSize));
    int32 MatchCount = 0;
    for (const PShaderParameter& Parameter : Reflection.Parameters)
    {
        const PMaterialValue* Value = FindValue(Asset, Parameter.Variable.Name);
        const bool bMatches = Value && PShaderParameterValues::IsMatch(Parameter, Value->Components);
        MatchCount += bMatches ? 1 : 0;
        if (Parameter.Kind == PShaderParameterKind::Texture)
        {
            const uint32 TextureIndex = FindTextureIndex(Parameter, Value);
            PShaderParameterValues::WriteTexture(MaterialBytes, Parameter.Variable, TextureIndex);
            continue;
        }
        PShaderParameterValues::Write(
            MaterialBytes, Parameter.Variable, bMatches ? Value->Components : Parameter.Default);
    }

    // The parameters are not known before the first compile, and a new version can have others.
    const bool bCurrent = Shader.HasBytecode() && !Shader.IsCompiling() && !Shader.HasPendingBytecode();
    const bool bMismatch = MatchCount < Asset.Values.Num();
    if (bMismatch && bCurrent)
    {
        ReportMismatches(Material, Asset, Shader);
    }

    // A mismatch waits for the shader that it is reported for.
    Material.bUploaded = !bMismatch || bCurrent;
    Material.ParameterVersion = Shader.GetVersion();

    if (!(MaterialBytes == Material.Bytes))
    {
        Material.Bytes = MaterialBytes;
        if (!MaterialBytes.IsEmpty())
        {
            const PString Name = "Parameters of " + Asset.Guid.ToString();
            PShaderParameterValues::Upload(Device, List, MaterialBytes, Name, Material.Buffer);
        }
    }
    Material.ParameterIndex = MaterialBytes.IsEmpty() ? PDevice::InvalidDescriptorIndex
                                                      : Device.GetBuffer(Material.Buffer).GetConstantBufferIndex();
}

uint32 PRenderer::GetTextureIndex(PTextureAssetHandle Handle) const
{
    return Device.GetTexture(AssetManager.GetTexture(Handle).Texture).GetShaderResourceIndex();
}

uint32 PRenderer::FindTextureIndex(const PShaderParameter& Parameter, const PMaterialValue* Value) const
{
    const PTextureAssetHandle Texture = Value ? AssetManager.FindTexture(Value->Texture.Guid) : PTextureAssetHandle();
    return Texture.IsValid() ? GetTextureIndex(Texture) : DefaultTextures[static_cast<int32>(Parameter.DefaultTexture)];
}

void PRenderer::ReportMismatches(PRenderMaterial& Material, const PMaterialAsset& Asset, const PShader& Shader) const
{
    if (Material.ReportedVersion != Shader.GetVersion() || Material.ReportedRevision != Asset.Revision)
    {
        Material.ReportedVersion = Shader.GetVersion();
        Material.ReportedRevision = Asset.Revision;
        Material.ReportedNames.Clear();
    }
    for (const PMaterialValue& Value : Asset.Values)
    {
        if (Material.ReportedNames.Contains(Value.Name))
        {
            continue;
        }
        const PString Mismatch = PShaderParameterValues::GetMismatch(
            Shader.GetReflection().Parameters, Asset.Surface, Value.Name, Value.Components);
        if (!Mismatch.IsEmpty())
        {
            Material.ReportedNames.Add(Value.Name);
            PE_LOG(LogRenderer, Warning, "The material {}: {}", Asset.Guid.ToString(), Mismatch);
        }
    }
}

void PRenderer::UpdateParameterHash(PSurfaceShader& SurfaceShader) const
{
    if (!SurfaceShader.PixelShader.IsValid())
    {
        return;
    }
    const PShader& Shader = ShaderLibrary.GetShader(SurfaceShader.PixelShader);
    if (SurfaceShader.ParameterHashVersion == Shader.GetVersion())
    {
        return;
    }
    SurfaceShader.ParameterHashVersion = Shader.GetVersion();
    SurfaceShader.ParameterHash = 0;
    for (const PShaderParameter& Parameter : Shader.GetReflection().Parameters)
    {
        const PShaderVariable& Variable = Parameter.Variable;
        for (const PString* Text : {&Variable.Name, &Variable.TypeName})
        {
            const uint64 TextHash = PHash::HashBytes(Text->CStr(), static_cast<uint64>(Text->Length()));
            SurfaceShader.ParameterHash = PHash::Combine(SurfaceShader.ParameterHash, TextHash);
        }
        SurfaceShader.ParameterHash = PHash::Combine(SurfaceShader.ParameterHash, Variable.Offset);
    }
}

const PRenderer::PCullResult& PRenderer::Cull(const PMatrix& WorldToClip, bool bDepthClip)
{
    for (int32 Index = 0; Index < CullResultCount; ++Index)
    {
        const PCullResult& Result = CullResults[Index];
        if (Result.bDepthClip == bDepthClip && Result.WorldToClip == WorldToClip &&
            Result.Visible.Num() == ObjectBounds.Num())
        {
            return Result;
        }
    }
    PE_CPU_SCOPE("FrustumCulling");
    const int32 ResultIndex = CullResultCount < MaxCullResults ? CullResultCount++ : NextCullResult;
    NextCullResult = (ResultIndex + 1) % MaxCullResults;
    PCullResult& Result = CullResults[ResultIndex];
    Result.WorldToClip = WorldToClip;
    Result.bDepthClip = bDepthClip;
    Result.CulledCount = 0;
    Result.Visible.SetNum(ObjectBounds.Num());

    // A point is in the view where X, Y and W - Z are between -W and W, and Z is at least 0. A plane is the sum or the
    // difference of two columns. Without depth clipping, Z can be anything.
    const auto Column = [&WorldToClip](int32 Index)
    {
        return PVector4{
            WorldToClip.M[0][Index], WorldToClip.M[1][Index], WorldToClip.M[2][Index], WorldToClip.M[3][Index]};
    };
    const PVector4 X = Column(0);
    const PVector4 Y = Column(1);
    const PVector4 Z = Column(2);
    const PVector4 W = Column(3);
    const PVector4 Planes[6] = {W + X, W - X, W + Y, W - Y, W - Z, Z};
    const int32 PlaneCount = bDepthClip ? 6 : 4;
    for (int32 Index = 0; Index < ObjectBounds.Num(); ++Index)
    {
        const PObjectBounds& Bounds = ObjectBounds[Index];
        bool bVisible = true;
        if (Bounds.Extent.X >= 0.0f)
        {
            for (int32 PlaneIndex = 0; PlaneIndex < PlaneCount; ++PlaneIndex)
            {
                const PVector4& Plane = Planes[PlaneIndex];
                const float Distance = Plane.X * Bounds.Center.X + Plane.Y * Bounds.Center.Y +
                                       Plane.Z * Bounds.Center.Z + Plane.W;
                const float Radius = PMath::Abs(Plane.X) * Bounds.Extent.X + PMath::Abs(Plane.Y) * Bounds.Extent.Y +
                                     PMath::Abs(Plane.Z) * Bounds.Extent.Z;
                if (Distance + Radius < 0.0f)
                {
                    bVisible = false;
                    break;
                }
            }
        }
        Result.Visible[Index] = bVisible ? 1 : 0;
        Result.CulledCount += !bVisible && ObjectEntities[Index].IsValid() ? 1 : 0;
    }
    return Result;
}

void PRenderer::FindDraws(const PMeshDrawArgs& Args)
{
    const PMeshPassDesc& PassDesc = MeshPasses[static_cast<int32>(Args.Pass.Index)].Desc;
    const PMeshPassMaterials DrawnMaterials = PassDesc.Materials;
    const PArray<uint8>* Visible = nullptr;
    LastCulledCount = 0;
    if (Args.bCull && bFrustumCulling)
    {
        const PCullResult& Result = Cull(Args.CullWorldToClip, PassDesc.bDepthClip);
        Visible = &Result.Visible;
        LastCulledCount = Result.CulledCount;
    }
    DrawKeys.Clear();
    DrawnObjects.Clear();
    DrawnObjects.SetNum(ObjectData.Num());
    for (const PEntityHandle Entity : Args.Entities)
    {
        const int32 RecordIndex = static_cast<int32>(Entity.Index);
        if (RecordIndex < ObjectRecords.Num() && ObjectRecords[RecordIndex].Entity == Entity &&
            ObjectRecords[RecordIndex].ExtractNumber == ExtractNumber)
        {
            DrawnObjects[ObjectRecords[RecordIndex].ObjectIndex] = 1;
        }
    }
    for (int32 Index = 0; Index < Draws.Num(); ++Index)
    {
        const PRenderDraw& Draw = Draws[Index];
        if (!PEnumFlags::HasAny(DrawnMaterials, Draw.BlendMode) ||
            (!Args.Entities.IsEmpty() && DrawnObjects[Draw.ObjectIndex] == 0) ||
            (Visible != nullptr && (*Visible)[Draw.ObjectIndex] == 0))
        {
            continue;
        }

        uint32 Nearness = 0;
        if (Args.bSortBackToFront)
        {
            const PMeshAsset& Mesh = AssetManager.GetMesh(Draw.Mesh);
            const PVector3 Center = (Mesh.BoundsMin + Mesh.BoundsMax) * 0.5f;
            const PMatrix& ObjectToWorld = ObjectData[Draw.ObjectIndex].ObjectToWorld;
            const PVector3 Offset = ObjectToWorld.TransformPosition(Center) - Args.ViewOrigin;

            // The bits of positive floats have the order of their values.
            Nearness = ~std::bit_cast<uint32>(PVector3::Dot(Offset, Offset));
        }

        // The index keeps the order of equal distances.
        DrawKeys.Add(static_cast<uint64>(Nearness) << 32 | static_cast<uint32>(Index));
    }
    if (Args.bSortBackToFront)
    {
        DrawKeys.Sort();
    }
}

PPipelineHandle
PRenderer::FindPipeline(const PRenderMaterial& Material, int32 PassIndex, bool bMirrored, PGraphicsPipelineKey& Key)
{
    PSurfaceShader& Shader = SurfaceShaders[Material.ShaderIndices[PassIndex]];
    const int32 Index = bMirrored ? 1 : 0;
    if (Shader.DrawNumbers[Index] != DrawNumber)
    {
        Shader.DrawNumbers[Index] = DrawNumber;
        Key.PixelShader = Shader.PixelShader;

        // The winding of a mirrored object on the screen is the other way round.
        const PCullMode CullMode = bMirrored ? PCullMode::Front : PCullMode::Back;
        Key.CullMode = Shader.bTwoSided ? PCullMode::None : CullMode;

        // Not the last pipeline that worked, because its parameters can be in other places.
        Shader.Pipelines[Index] = PipelineCache.GetCurrentPipeline(Key);
        UpdateParameterHash(Shader);
    }

    // If one of the shaders has an error, it can be older than the other, with its parameters in other places.
    const bool bSameParameters = Shader.ParameterHash == 0 || Shader.ParameterHash == Material.ParameterHash;
    return bSameParameters ? Shader.Pipelines[Index] : PPipelineHandle();
}
