#include "Renderer/Renderer.h"

#include "Asset/AssetManager.h"
#include "Asset/EngineAssets.h"
#include "Core/Assert.h"
#include "Core/Math/Math.h"
#include "Core/Misc/Guid.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderParameterValues.h"
#include "Renderer/RendererLog.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "Scene/Light.h"
#include "Scene/MeshComponent.h"
#include "Scene/Scene.h"

#include <bit>
#include <iterator>
#include <utility>

namespace
{
// Matches PDrawConstants in Opaque.hlsl.
struct POpaqueConstants
{
    uint32 ObjectBufferIndex;
    uint32 ObjectIndex;
    uint32 ParameterIndex;
    float AlphaCutoff;
    uint32 bMirrored;
};

constexpr const char* ShaderPath = "/Engine/Shaders/Private/Opaque.hlsl";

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
}

PRenderer::PRenderer(
    PDevice& InDevice, PShaderLibrary& InShaderLibrary, PPipelineCache& InPipelineCache, PAssetManager& InAssetManager)
    : Device(InDevice),
      ShaderLibrary(InShaderLibrary),
      PipelineCache(InPipelineCache),
      AssetManager(InAssetManager)
{
    PShaderDesc VertexShader;
    VertexShader.VirtualPath = ShaderPath;
    VertexShader.EntryPoint = "VertexMain";
    VertexShader.Stage = PShaderStage::Vertex;
    PipelineKey.VertexShader = ShaderLibrary.Load(VertexShader);
    PipelineKey.VertexLayout = PMeshAsset::GetVertexLayout();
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

void PRenderer::Extract(const PScene& Scene)
{
    ObjectData.Clear();
    OpaqueDraws.Clear();
    TranslucentDraws.Clear();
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
            const int32 ObjectIndex = ObjectData.Add(PObjectData::Make(ObjectToWorld));
            for (const PMeshSection& Section : AssetManager.GetMesh(Mesh).Sections)
            {
                const PMaterialAssetHandle Material = FindMaterial(Component, Section);
                UseMaterial(Material);
                const bool bTranslucent = AssetManager.GetMaterial(Material).BlendMode == PBlendMode::Translucent;
                (bTranslucent ? TranslucentDraws : OpaqueDraws)
                    .Add({ObjectIndex, Mesh, Section.FirstIndex, Section.IndexCount, Material, bMirrored});
            }
        });
    if (!OpaqueDraws.IsEmpty() || !TranslucentDraws.IsEmpty())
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

void PRenderer::DrawOpaque(PRenderGraphContext& Context)
{
    RecordDraws(Context, OpaqueDraws);
}

void PRenderer::DrawTranslucent(PRenderGraphContext& Context, const PVector3& ViewOrigin)
{
    SortKeys.Clear();
    for (int32 Index = 0; Index < TranslucentDraws.Num(); ++Index)
    {
        const PRenderDraw& Draw = TranslucentDraws[Index];
        const PMeshAsset& Mesh = AssetManager.GetMesh(Draw.Mesh);
        const PVector3 Center = (Mesh.BoundsMin + Mesh.BoundsMax) * 0.5f;
        const PVector3 Offset = ObjectData[Draw.ObjectIndex].ObjectToWorld.TransformPosition(Center) - ViewOrigin;

        // The bits of positive floats have the order of their values. The index keeps the order of equal distances.
        const uint32 Nearness = ~std::bit_cast<uint32>(PVector3::Dot(Offset, Offset));
        SortKeys.Add(static_cast<uint64>(Nearness) << 32 | static_cast<uint32>(Index));
    }
    SortKeys.Sort();

    SortedDraws.Clear();
    for (const uint64 Key : SortKeys)
    {
        SortedDraws.Add(TranslucentDraws[static_cast<int32>(Key & 0xFFFFFFFF)]);
    }
    RecordDraws(Context, SortedDraws);
}

void PRenderer::RecordDraws(PRenderGraphContext& Context, const PArray<PRenderDraw>& Draws)
{
    if (Draws.IsEmpty())
    {
        return;
    }

    UpdatePipelines(Context);
    PCommandList& List = Context.GetCommandList();
    POpaqueConstants Constants;
    Constants.ObjectBufferIndex = Device.GetBuffer(ObjectBuffer.Handle).GetShaderResourceIndex();
    PPipelineHandle BoundPipeline;
    PMeshAssetHandle BoundMesh;
    for (const PRenderDraw& Draw : Draws)
    {
        const int32 PipelineIndex = Draw.bMirrored ? 1 : 0;
        const PRenderMaterial* Material = &Materials[static_cast<int32>(Draw.Material.Index)];
        PPipelineHandle Pipeline = SurfaceShaders[Material->ShaderIndex].Pipelines[PipelineIndex];
        if (!Pipeline.IsValid())
        {
            Material = &Materials[static_cast<int32>(DefaultMaterial.Index)];
            Pipeline = SurfaceShaders[Material->ShaderIndex].Pipelines[PipelineIndex];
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

int32 PRenderer::GetObjectCount() const
{
    return ObjectData.Num();
}

int32 PRenderer::GetLightCount() const
{
    return LightData.Num();
}

int32 PRenderer::GetDirectionalLightCount() const
{
    return DirectionalLightCount;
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
        if (!SurfaceShader.bShaderLoaded || !(SurfaceShader.SurfacePath == SurfacePath))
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

void PRenderer::ExtractLights(const PScene& Scene)
{
    LightData.Clear();
    Scene.ForEachComponent<PDirectionalLightComponent>(
        [this, &Scene](PEntityHandle Entity, const PDirectionalLightComponent& Light)
        {
            if (Light.Illuminance > 0.0f)
            {
                LightData.Add(PLightData::Make(Light, Scene.GetWorldMatrix(Entity)));
            }
        });
    DirectionalLightCount = LightData.Num();
    const auto AddLocalLight = [this, &Scene](PEntityHandle Entity, const auto& Light)
    {
        if (Light.Intensity > 0.0f && Light.Range > 0.0f)
        {
            LightData.Add(PLightData::Make(Light, Scene.GetWorldMatrix(Entity)));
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
        Material.ShaderIndex = UseSurfaceShader(Asset.Surface, ShadingModelPath, Asset.BlendMode, Asset.bTwoSided);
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
    const PString& SurfacePath, const PString& ShadingModelPath, PBlendMode BlendMode, bool bTwoSided)
{
    const PString Key = PString::Format(
        "{}|{}|{}|{}", SurfacePath, ShadingModelPath, static_cast<int32>(BlendMode), bTwoSided);
    if (const int32* Found = SurfaceShaderIndices.Find(Key))
    {
        PSurfaceShader& Shader = SurfaceShaders[*Found];
        Shader.bUsed = true;
        if (!Shader.bShaderLoaded)
        {
            ShaderLibrary.Load(ShaderLibrary.GetShader(Shader.PixelShader).GetDesc());
            Shader.bShaderLoaded = true;
        }
        return *Found;
    }

    PShaderDesc Desc;
    Desc.VirtualPath = ShaderPath;
    Desc.EntryPoint = "PixelMain";
    Desc.Stage = PShaderStage::Pixel;
    Desc.Defines.Add({SurfaceFileDefine, PString::Format("\"{}\"", SurfacePath)});
    Desc.Defines.Add({ShadingModelFileDefine, PString::Format("\"{}\"", ShadingModelPath)});
    if (BlendMode == PBlendMode::Masked)
    {
        Desc.Defines.Add({AlphaMaskDefine, "1"});
    }
    if (BlendMode == PBlendMode::Translucent)
    {
        Desc.Defines.Add({TranslucentDefine, "1"});
    }
    if (bTwoSided)
    {
        Desc.Defines.Add({TwoSidedDefine, "1"});
    }
    PSurfaceShader Shader;
    Shader.SurfacePath = SurfacePath;
    Shader.BlendMode = BlendMode;
    Shader.bTwoSided = bTwoSided;
    Shader.bUsed = true;
    Shader.bShaderLoaded = true;
    Shader.PixelShader = ShaderLibrary.Load(Desc);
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
    const PShader& Shader = ShaderLibrary.GetShader(SurfaceShaders[Material.ShaderIndex].PixelShader);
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

void PRenderer::UpdatePipelines(const PRenderGraphContext& Context)
{
    PGraphicsPipelineKey Key = PipelineKey;
    Key.ColorFormat = Context.GetColorFormat();
    Key.DepthFormat = Context.GetDepthFormat();
    for (PSurfaceShader& Shader : SurfaceShaders)
    {
        if (!Shader.bShaderLoaded)
        {
            continue;
        }
        Key.PixelShader = Shader.PixelShader;
        const bool bTranslucent = Shader.BlendMode == PBlendMode::Translucent;
        Key.bDepthWrite = !bTranslucent;
        Key.Blend = bTranslucent ? PBlendDesc::AlphaBlend() : PBlendDesc();

        // Not the last pipeline that worked, because its parameters can be in other places.
        Key.CullMode = Shader.bTwoSided ? PCullMode::None : PCullMode::Back;
        const PPipelineHandle Pipeline = PipelineCache.GetCurrentPipeline(Key);

        // The winding on the screen is the other way round.
        Key.CullMode = Shader.bTwoSided ? PCullMode::None : PCullMode::Front;
        const PPipelineHandle MirroredPipeline = PipelineCache.GetCurrentPipeline(Key);
        const bool bValid = Pipeline.IsValid() && MirroredPipeline.IsValid();
        Shader.Pipelines[0] = bValid ? Pipeline : PPipelineHandle();
        Shader.Pipelines[1] = bValid ? MirroredPipeline : PPipelineHandle();
    }
}
