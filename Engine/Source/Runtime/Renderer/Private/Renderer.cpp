#include "Renderer/Renderer.h"

#include "Asset/AssetManager.h"
#include "Core/Math/Math.h"
#include "Core/Misc/Guid.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "Scene/MeshComponent.h"
#include "Scene/Scene.h"

namespace
{
// Matches PDrawConstants in Opaque.hlsl.
struct POpaqueConstants
{
    uint32 ObjectBufferIndex;
    uint32 ObjectIndex;
};

PShaderHandle LoadOpaqueShader(PShaderLibrary& ShaderLibrary, const char* EntryPoint, PShaderStage Stage)
{
    PShaderDesc Desc;
    Desc.VirtualPath = "/Engine/Shaders/Private/Opaque.hlsl";
    Desc.EntryPoint = EntryPoint;
    Desc.Stage = Stage;
    return ShaderLibrary.Load(Desc);
}
}

PRenderer::PRenderer(
    PDevice& InDevice, PShaderLibrary& InShaderLibrary, PPipelineCache& InPipelineCache, PAssetManager& InAssetManager)
    : Device(InDevice),
      PipelineCache(InPipelineCache),
      AssetManager(InAssetManager)
{
    PipelineKey.VertexShader = LoadOpaqueShader(InShaderLibrary, "VertexMain", PShaderStage::Vertex);
    PipelineKey.PixelShader = LoadOpaqueShader(InShaderLibrary, "PixelMain", PShaderStage::Pixel);
    PipelineKey.VertexLayout = PMeshAsset::GetVertexLayout();
    CreateObjectBuffer(InitialObjectCapacity);
}

PRenderer::~PRenderer()
{
    Device.DestroyBuffer(ObjectBuffer);
}

void PRenderer::Extract(const PScene& Scene)
{
    Objects.Clear();
    ObjectData.Clear();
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
            Objects.Add({Mesh, PObjectData::IsMirrored(ObjectToWorld)});
            ObjectData.Add(PObjectData::Make(ObjectToWorld));
        });
}

void PRenderer::Upload(PCommandList& List)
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

void PRenderer::DrawOpaque(PRenderGraphContext& Context)
{
    if (Objects.IsEmpty())
    {
        return;
    }

    PipelineKey.ColorFormat = Context.GetColorFormat();
    PipelineKey.DepthFormat = Context.GetDepthFormat();
    PipelineKey.CullMode = PCullMode::Back;
    const PPipelineHandle Pipeline = PipelineCache.GetPipeline(PipelineKey);

    // The winding on the screen is the other way round.
    PipelineKey.CullMode = PCullMode::Front;
    const PPipelineHandle MirroredPipeline = PipelineCache.GetPipeline(PipelineKey);
    if (!Pipeline.IsValid() || !MirroredPipeline.IsValid())
    {
        return;
    }

    PCommandList& List = Context.GetCommandList();
    POpaqueConstants Constants;
    Constants.ObjectBufferIndex = Device.GetBuffer(ObjectBuffer).GetShaderResourceIndex();
    PPipelineHandle BoundPipeline;
    PMeshAssetHandle BoundMesh;
    for (int32 Index = 0; Index < Objects.Num(); ++Index)
    {
        const PRenderObject& Object = Objects[Index];
        const PPipelineHandle ObjectPipeline = Object.bMirrored ? MirroredPipeline : Pipeline;
        if (ObjectPipeline != BoundPipeline)
        {
            List.SetPipeline(ObjectPipeline);
            BoundPipeline = ObjectPipeline;
        }

        const PMeshAsset& Mesh = AssetManager.GetMesh(Object.Mesh);
        if (Object.Mesh != BoundMesh)
        {
            for (int32 Stream = 0; Stream < PMeshAsset::StreamCount; ++Stream)
            {
                List.SetVertexBuffer(Stream, Mesh.VertexBuffers[Stream]);
            }
            List.SetIndexBuffer(Mesh.IndexBuffer);
            BoundMesh = Object.Mesh;
        }

        Constants.ObjectIndex = static_cast<uint32>(Index);
        List.SetDrawConstants(Constants);
        List.DrawIndexed(Mesh.IndexCount);
    }
}

int32 PRenderer::GetObjectCount() const
{
    return Objects.Num();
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
