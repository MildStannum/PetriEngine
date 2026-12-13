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
#include "Scene/MeshComponent.h"
#include "Scene/Scene.h"

#include <iterator>

namespace
{
// Matches PDrawConstants in Opaque.hlsl.
struct POpaqueConstants
{
    uint32 ObjectBufferIndex;
    uint32 ObjectIndex;
    uint32 ParameterIndex;
};

constexpr const char* ShaderPath = "/Engine/Shaders/Private/Opaque.hlsl";

// The quoted virtual path of the surface file.
constexpr const char* SurfaceFileDefine = "PE_SURFACE_FILE";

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
    CreateObjectBuffer(InitialObjectCapacity);

    // In the order of PShaderDefaultTexture. They are never imported again, so the indices stay the same.
    const PGuid Textures[] = {PEngineAssets::WhiteTexture, PEngineAssets::BlackTexture, PEngineAssets::NormalTexture};
    static_assert(std::size(Textures) == PShaderParameters::DefaultTextureCount);
    for (int32 Index = 0; Index < PShaderParameters::DefaultTextureCount; ++Index)
    {
        DefaultTextures[Index] = GetTextureIndex(AssetManager.FindTexture(Textures[Index]));
    }
}

PRenderer::~PRenderer()
{
    Device.DestroyBuffer(ObjectBuffer);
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

void PRenderer::Extract(const PScene& Scene)
{
    ObjectData.Clear();
    Draws.Clear();
    for (const PMaterialAssetHandle Material : UsedMaterials)
    {
        Materials[static_cast<int32>(Material.Index)].bUsed = false;
    }
    UsedMaterials.Clear();
    for (PSurface& Surface : Surfaces)
    {
        Surface.bUsed = false;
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
                Draws.Add({ObjectIndex, Mesh, Section.FirstIndex, Section.IndexCount, Material, bMirrored});
            }
        });
    if (!Draws.IsEmpty())
    {
        // It replaces the materials that cannot be drawn.
        UseMaterial(DefaultMaterial);
    }
    ReleaseUnusedSurfaces();
}

void PRenderer::Upload(PCommandList& List)
{
    UploadObjects(List);
    for (const PMaterialAssetHandle Material : UsedMaterials)
    {
        UploadMaterial(List, Material);
    }
}

void PRenderer::DrawOpaque(PRenderGraphContext& Context)
{
    if (Draws.IsEmpty())
    {
        return;
    }

    UpdatePipelines(Context);
    PCommandList& List = Context.GetCommandList();
    POpaqueConstants Constants;
    Constants.ObjectBufferIndex = Device.GetBuffer(ObjectBuffer).GetShaderResourceIndex();
    PPipelineHandle BoundPipeline;
    PMeshAssetHandle BoundMesh;
    for (const PRenderDraw& Draw : Draws)
    {
        const int32 PipelineIndex = Draw.bMirrored ? 1 : 0;
        const PRenderMaterial* Material = &Materials[static_cast<int32>(Draw.Material.Index)];
        PPipelineHandle Pipeline = Surfaces[Material->SurfaceIndex].Pipelines[PipelineIndex];
        if (!Pipeline.IsValid())
        {
            Material = &Materials[static_cast<int32>(DefaultMaterial.Index)];
            Pipeline = Surfaces[Material->SurfaceIndex].Pipelines[PipelineIndex];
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
        List.SetDrawConstants(Constants);
        List.DrawIndexed(static_cast<int32>(Draw.IndexCount), 1, static_cast<int32>(Draw.FirstIndex));
    }
}

int32 PRenderer::GetObjectCount() const
{
    return ObjectData.Num();
}

const PShader* PRenderer::FindSurfaceShader(const PString& SurfacePath) const
{
    const int32* Index = SurfaceIndices.Find(SurfacePath);
    const bool bLoaded = Index && Surfaces[*Index].bShaderLoaded;
    return bLoaded ? &ShaderLibrary.GetShader(Surfaces[*Index].PixelShader) : nullptr;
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

void PRenderer::CreateObjectBuffer(int32 Capacity)
{
    PBufferDesc Desc;
    Desc.Size = static_cast<uint64>(Capacity) * sizeof(PObjectData);
    Desc.Stride = sizeof(PObjectData);
    Desc.Usage = PBufferUsage::ShaderResource;
    ObjectBuffer = Device.CreateBuffer(Desc, "Object Data");
    ObjectCapacity = Capacity;
}

void PRenderer::UploadObjects(PCommandList& List)
{
    if (ObjectData.IsEmpty())
    {
        return;
    }
    if (ObjectData.Num() > ObjectCapacity)
    {
        int32 Capacity = ObjectCapacity;
        while (Capacity < ObjectData.Num())
        {
            Capacity *= 2;
        }
        Device.DestroyBuffer(ObjectBuffer);
        CreateObjectBuffer(Capacity);
    }

    // A larger upload would create its own upload buffer every frame.
    constexpr int32 MaxUploadCount = static_cast<int32>(PDevice::UploadPageSize / sizeof(PObjectData));
    for (int32 First = 0; First < ObjectData.Num(); First += MaxUploadCount)
    {
        const int32 Count = PMath::Min(ObjectData.Num() - First, MaxUploadCount);
        const uint64 Offset = static_cast<uint64>(First) * sizeof(PObjectData);
        const uint64 Size = static_cast<uint64>(Count) * sizeof(PObjectData);
        List.UploadBuffer(ObjectBuffer, Offset, &ObjectData[First], Size);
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
        Material.SurfaceIndex = UseSurface(Asset.Surface);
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

int32 PRenderer::UseSurface(const PString& VirtualPath)
{
    if (const int32* Found = SurfaceIndices.Find(VirtualPath))
    {
        PSurface& Surface = Surfaces[*Found];
        Surface.bUsed = true;
        if (!Surface.bShaderLoaded)
        {
            ShaderLibrary.Load(ShaderLibrary.GetShader(Surface.PixelShader).GetDesc());
            Surface.bShaderLoaded = true;
        }
        return *Found;
    }

    PShaderDesc Desc;
    Desc.VirtualPath = ShaderPath;
    Desc.EntryPoint = "PixelMain";
    Desc.Stage = PShaderStage::Pixel;
    Desc.Defines.Add({SurfaceFileDefine, PString::Format("\"{}\"", VirtualPath)});
    PSurface Surface;
    Surface.bUsed = true;
    Surface.bShaderLoaded = true;
    Surface.PixelShader = ShaderLibrary.Load(Desc);
    const int32 Index = Surfaces.Add(Surface);
    SurfaceIndices.Add(VirtualPath, Index);
    return Index;
}

void PRenderer::ReleaseUnusedSurfaces()
{
    for (PSurface& Surface : Surfaces)
    {
        if (Surface.bShaderLoaded && !Surface.bUsed)
        {
            ShaderLibrary.Release(Surface.PixelShader);
            Surface.bShaderLoaded = false;
        }
    }
}

void PRenderer::UploadMaterial(PCommandList& List, PMaterialAssetHandle Handle)
{
    PRenderMaterial& Material = Materials[static_cast<int32>(Handle.Index)];
    const PMaterialAsset& Asset = AssetManager.GetMaterial(Handle);
    const PShader& Shader = ShaderLibrary.GetShader(Surfaces[Material.SurfaceIndex].PixelShader);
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
    for (PSurface& Surface : Surfaces)
    {
        if (!Surface.bShaderLoaded)
        {
            continue;
        }
        Key.PixelShader = Surface.PixelShader;

        // Not the last pipeline that worked, because its parameters can be in other places.
        Key.CullMode = PCullMode::Back;
        const PPipelineHandle Pipeline = PipelineCache.GetCurrentPipeline(Key);

        // The winding on the screen is the other way round.
        Key.CullMode = PCullMode::Front;
        const PPipelineHandle MirroredPipeline = PipelineCache.GetCurrentPipeline(Key);
        const bool bValid = Pipeline.IsValid() && MirroredPipeline.IsValid();
        Surface.Pipelines[0] = bValid ? Pipeline : PPipelineHandle();
        Surface.Pipelines[1] = bValid ? MirroredPipeline : PPipelineHandle();
    }
}
