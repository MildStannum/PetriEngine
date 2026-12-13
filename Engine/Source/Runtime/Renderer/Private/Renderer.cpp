#include "Renderer/Renderer.h"

#include "Asset/AssetManager.h"
#include "Asset/EngineAssets.h"
#include "Core/Assert.h"
#include "Core/Math/Math.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Hash.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderParameterValues.h"
#include "Renderer/RendererLog.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "Scene/Light.h"
#include "Scene/MeshComponent.h"
#include "Scene/Scene.h"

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

    PShaderDesc VertexShader;
    VertexShader.VirtualPath = Desc.ShaderPath;
    VertexShader.EntryPoint = "VertexMain";
    VertexShader.Stage = PShaderStage::Vertex;
    const int32 Index = MeshPasses.Add({Desc, ShaderLibrary.Load(VertexShader)});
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
    std::swap(ObjectData, PrevObjectData);
    ObjectData.Clear();
    ObjectEntities.Clear();
    Draws.Clear();
    for (const PMaterialAssetHandle Material : UsedMaterials)
    {
        Materials[static_cast<int32>(Material.Index)].bUsed = false;
    }
    UsedMaterials.Clear();
    for (PSurfaceShader& Shader : SurfaceShaders)
    {
        Shader.bUsed = false;
    }
    DefaultMaterial = AssetManager.FindMaterial(PEngineAssets::DefaultMaterial);
    PE_ASSERT(DefaultMaterial.IsValid());

    Scene.ForEachComponent<PMeshComponent>(
        [this, &Scene](PEntityHandle Entity, const PMeshComponent& Component)
        {
            if (!Component.Mesh.IsValid())
            {
                return;
            }
            const PMeshAssetHandle Mesh = AssetManager.LoadMesh(Component.Mesh);
            if (!Mesh.IsValid())
            {
                return;
            }
            const PMatrix ObjectToWorld = Scene.GetWorldMatrix(Entity);
            const bool bMirrored = PObjectData::IsMirrored(ObjectToWorld);
            const int32 ObjectIndex = AddObject(Entity, ObjectToWorld);
            for (const PMeshSection& Section : AssetManager.GetMesh(Mesh).Sections)
            {
                const PMaterialAssetHandle Material = FindMaterial(Component, Section);
                UseMaterial(Material);
                const PMeshPassMaterials BlendMode = GetFlag(AssetManager.GetMaterial(Material).BlendMode);
                Draws.Add({ObjectIndex, Mesh, Section.FirstIndex, Section.IndexCount, Material, BlendMode, bMirrored});
            }
        });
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
    UploadFrameBuffer(List, ObjectBuffer, ObjectData.GetData(), ObjectData.Num());
    UploadFrameBuffer(List, LightBuffer, LightData.GetData(), LightData.Num());
    for (const PMaterialAssetHandle Material : UsedMaterials)
    {
        UploadMaterial(List, Material);
    }
}

void PRenderer::Draw(PRenderGraphContext& Context, const PMeshDrawArgs& Args)
{
    PE_ASSERT(Args.Pass.IsValid());
    const int32 PassIndex = static_cast<int32>(Args.Pass.Index);
    const PMeshPass& Pass = MeshPasses[PassIndex];
    PE_ASSERT(Pass.Desc.PixelShader == PMeshPassPixelShader::Always || Context.GetColorCount() == 0);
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
    for (const uint64 DrawKey : DrawKeys)
    {
        const PRenderDraw& Draw = Draws[static_cast<int32>(DrawKey & 0xFFFFFFFF)];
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

        if (Draw.Mesh != BoundMesh)
        {
            const PMeshAsset& Mesh = AssetManager.GetMesh(Draw.Mesh);
            for (int32 Stream = 0; Stream < PMeshAsset::StreamCount; ++Stream)
            {
                List.SetVertexBuffer(Stream, Mesh.VertexBuffers[Stream]);
            }
            List.SetIndexBuffer(Mesh.IndexBuffer);
            BoundMesh = Draw.Mesh;
        }

        Constants.ObjectIndex = static_cast<uint32>(Draw.ObjectIndex);
        Constants.ParameterIndex = Material->ParameterIndex;
        Constants.AlphaCutoff = Material->AlphaCutoff;
        Constants.bMirrored = Draw.bMirrored ? 1 : 0;
        List.SetDrawConstants(Constants);
        List.DrawIndexed(static_cast<int32>(Draw.IndexCount), 1, static_cast<int32>(Draw.FirstIndex));
    }
}

void PRenderer::DrawOpaque(PRenderGraphContext& Context)
{
    PMeshDrawArgs Args;
    Args.Pass = OpaquePass;
    Draw(Context, Args);
}

void PRenderer::DrawTranslucent(PRenderGraphContext& Context, const PVector3& ViewOrigin)
{
    PMeshDrawArgs Args;
    Args.Pass = TranslucentPass;
    Args.bSortBackToFront = true;
    Args.ViewOrigin = ViewOrigin;
    Draw(Context, Args);
}

int32 PRenderer::GetObjectCount() const
{
    return ObjectData.Num();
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

int32 PRenderer::AddObject(PEntityHandle Entity, const PMatrix& ObjectToWorld)
{
    PObjectData Object = PObjectData::Make(ObjectToWorld);
    const int32 RecordIndex = static_cast<int32>(Entity.Index);
    if (RecordIndex >= ObjectRecords.Num())
    {
        ObjectRecords.SetNum(RecordIndex + 1);
    }
    PObjectRecord& Record = ObjectRecords[RecordIndex];
    if (Record.Entity == Entity && Record.ExtractNumber + 1 == ExtractNumber)
    {
        Object.PrevObjectToWorld = PrevObjectData[Record.ObjectIndex].ObjectToWorld;
    }
    Record = {Entity, ObjectData.Add(Object), ExtractNumber};
    ObjectEntities.Add(Entity);
    return Record.ObjectIndex;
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

void PRenderer::UploadFrameBuffer(PCommandList& List, PFrameBuffer& Buffer, const void* Data, int32 Count)
{
    if (Count > Buffer.Capacity)
    {
        int32 Capacity = Buffer.Capacity;
        while (Capacity < Count)
        {
            Capacity *= 2;
        }
        Device.DestroyBuffer(Buffer.Handle);
        CreateFrameBuffer(Buffer, Capacity);
    }

    // A larger upload would create its own upload buffer every frame.
    const int32 MaxUploadCount = static_cast<int32>(PDevice::UploadPageSize / Buffer.Stride);
    const uint8* Bytes = static_cast<const uint8*>(Data);
    for (int32 First = 0; First < Count; First += MaxUploadCount)
    {
        const uint64 Offset = static_cast<uint64>(First) * Buffer.Stride;
        const uint64 Size = static_cast<uint64>(PMath::Min(Count - First, MaxUploadCount)) * Buffer.Stride;
        List.UploadBuffer(Buffer.Handle, Offset, Bytes + Offset, Size);
    }
}

PMaterialAssetHandle PRenderer::FindMaterial(const PMeshComponent& Component, const PMeshSection& Section)
{
    for (const PMaterialOverride& Override : Component.Materials)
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
    if (!Material.bUsed)
    {
        const PMaterialAsset& Asset = AssetManager.GetMaterial(Handle);
        Material.bUsed = true;
        const PString& ShadingModelPath = ChooseShadingModel(Material, Asset).VirtualPath;
        Material.ShaderIndices.Clear();
        for (const PMeshPass& Pass : MeshPasses)
        {
            // The default material can replace any other.
            const bool bDrawn = PEnumFlags::HasAny(Pass.Desc.Materials, GetFlag(Asset.BlendMode));
            Material.ShaderIndices.Add(
                bDrawn || Handle == DefaultMaterial ? UseSurfaceShader(Pass.Desc, Asset, ShadingModelPath) : IndexNone);
        }
        const bool bTranslucent = Asset.BlendMode == PBlendMode::Translucent;
        const PMeshPassHandle EnginePass = bTranslucent ? TranslucentPass : OpaquePass;
        Material.ParameterShaderIndex = Material.ShaderIndices[static_cast<int32>(EnginePass.Index)];
        Material.AlphaCutoff = Asset.AlphaCutoff;
        UsedMaterials.Add(Handle);
        for (const PMaterialValue& Value : Asset.Values)
        {
            if (Value.Texture.Guid.IsValid())
            {
                AssetManager.LoadTexture(Value.Texture.Guid);
            }
        }
    }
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

int32 PRenderer::UseSurfaceShader(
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
        PSurfaceShader& Shader = SurfaceShaders[*Found];
        Shader.bUsed = true;
        if (!Shader.bShaderLoaded && Shader.PixelShader.IsValid())
        {
            ShaderLibrary.Load(ShaderLibrary.GetShader(Shader.PixelShader).GetDesc());
            Shader.bShaderLoaded = true;
        }
        return *Found;
    }

    PSurfaceShader Shader;
    Shader.bTwoSided = Asset.bTwoSided;
    Shader.bUsed = true;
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
    UpdateParameterHash(SurfaceShader);
    Material.ParameterHash = SurfaceShader.ParameterHash;
    const PShaderReflection& Reflection = Shader.GetReflection();

    // Made again every frame, so that a new value and a new version of the shader need no tracking.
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
    if (MatchCount < Asset.Values.Num() && bCurrent)
    {
        ReportMismatches(Material, Asset, Shader);
    }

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

void PRenderer::FindDraws(const PMeshDrawArgs& Args)
{
    const PMeshPassMaterials DrawnMaterials = MeshPasses[static_cast<int32>(Args.Pass.Index)].Desc.Materials;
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
            (!Args.Entities.IsEmpty() && DrawnObjects[Draw.ObjectIndex] == 0))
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
