#include "ViewportPicker.h"

#include "Core/Math/Math.h"
#include "EditorSelection.h"
#include "Launch/Engine.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/RenderGraph.h"
#include "Renderer/Renderer.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "Scene/Scene.h"

namespace
{
// Matches PDrawConstants in PickRead.hlsl.
struct PPickReadConstants
{
    uint32 SourceIndex;
    uint32 ResultIndex;
    uint32 X;
    uint32 Y;
};
}

void PViewportPicker::Initialize(PEngine& Engine)
{
    PMeshPassDesc Pass;
    Pass.Name = "EditorPick";
    Pass.ShaderPath = "/Engine/Shaders/Private/Editor/Pick.hlsl";
    Pass.Materials = PMeshPassMaterials::Opaque | PMeshPassMaterials::Masked | PMeshPassMaterials::Translucent;
    MeshPass = Engine.GetRenderer().RegisterMeshPass(Pass);

    PShaderDesc Shader;
    Shader.VirtualPath = "/Engine/Shaders/Private/Editor/PickRead.hlsl";
    Shader.EntryPoint = "ComputeMain";
    Shader.Stage = PShaderStage::Compute;
    ReadShader = Engine.GetShaderLibrary().Load(Shader);

    PBufferDesc Buffer;
    Buffer.Size = sizeof(uint32);
    Buffer.Usage = PBufferUsage::UnorderedAccess;
    ResultBuffer = Engine.GetDevice().CreateBuffer(Buffer, "Editor Pick Result");
    Buffer.Usage = PBufferUsage::None;
    Buffer.bCpuReadable = true;
    ReadbackBuffer = Engine.GetDevice().CreateBuffer(Buffer, "Editor Pick Readback");
}

void PViewportPicker::Shutdown(PEngine& Engine)
{
    if (ResultBuffer.IsValid())
    {
        Engine.GetDevice().DestroyBuffer(ResultBuffer);
        Engine.GetDevice().DestroyBuffer(ReadbackBuffer);
    }
}

void PViewportPicker::Update(PEngine& Engine, PEditorSelection& Selection)
{
    if (FramesLeft == 0 || --FramesLeft > 0)
    {
        return;
    }
    const uint32 Result = *static_cast<const uint32*>(Engine.GetDevice().GetBuffer(ReadbackBuffer).GetMappedData());
    if (Result == 0)
    {
        Selection.Set(PEntityHandle());
        return;
    }
    const PEntityHandle Entity = Entities[static_cast<int32>(Result - 1)];
    if (Engine.GetScene().IsAlive(Entity))
    {
        Selection.Set(Entity);
    }
}

void PViewportPicker::Request(int32 InX, int32 InY)
{
    X = InX;
    Y = InY;
    bRequested = true;
    FramesLeft = 0;
}

void PViewportPicker::AddPasses(PEngine& Engine, PRenderGraph& Graph)
{
    if (!bRequested)
    {
        return;
    }

    static const PName IdTexture = "EditorPickId";
    static const PName DepthTexture = "EditorPickDepth";
    const PGraphTextureDesc& Target = Graph.GetTextureDesc(PFrameResource::BackBuffer);
    PGraphTextureDesc Desc;
    Desc.Width = Target.Width;
    Desc.Height = Target.Height;
    Desc.Format = PPixelFormat::R32Uint;
    Desc.ClearColor = {0.0f, 0.0f, 0.0f, 0.0f};
    X = PMath::Clamp(X, 0, Desc.Width - 1);
    Y = PMath::Clamp(Y, 0, Desc.Height - 1);
    Graph.CreateTexture(IdTexture, Desc);
    Desc.Format = PPixelFormat::D32Float;
    Graph.CreateTexture(DepthTexture, Desc);

    Graph.AddRasterPass("EditorPick")
        .Write(IdTexture, PLoadAction::Clear)
        .Write(DepthTexture, PLoadAction::Clear)
        .Execute(
            [this, &Engine](PRenderGraphContext& Context)
            {
                const PGraphTextureDesc& Size = Context.GetDesc(IdTexture);
                const PViewConstants View = Engine.MakeViewConstants(Size.Width, Size.Height);
                Context.SetViewConstants(View);
                Context.GetCommandList().SetScissor(X, Y, 1, 1);

                // Culls with the view of the pixels around the one that is drawn, scaled to the whole clip space.
                constexpr float PixelCount = 3.0f;
                const float ScaleX = static_cast<float>(Size.Width) / PixelCount;
                const float ScaleY = static_cast<float>(Size.Height) / PixelCount;
                const float CenterX = (static_cast<float>(X) + 0.5f) * 2.0f / static_cast<float>(Size.Width) - 1.0f;
                const float CenterY = 1.0f - (static_cast<float>(Y) + 0.5f) * 2.0f / static_cast<float>(Size.Height);
                PMatrix PixelView = PMatrix::Identity;
                PixelView.M[0][0] = ScaleX;
                PixelView.M[1][1] = ScaleY;
                PixelView.M[3][0] = -ScaleX * CenterX;
                PixelView.M[3][1] = -ScaleY * CenterY;
                PMeshDrawArgs Args;
                Args.Pass = MeshPass;
                Args.bCull = true;
                Args.CullWorldToClip = View.WorldToClip * PixelView;
                Engine.GetRenderer().Draw(Context, Args);
            });
    Graph.AddComputePass("EditorPickRead", ReadShader)
        .Read(IdTexture)
        .AlwaysRun()
        .Execute(
            [this, &Engine](PRenderGraphContext& Context)
            {
                PPickReadConstants Constants;
                Constants.SourceIndex = Context.GetIndex(IdTexture);
                Constants.ResultIndex = Engine.GetDevice().GetBuffer(ResultBuffer).GetUnorderedAccessIndex();
                Constants.X = static_cast<uint32>(X);
                Constants.Y = static_cast<uint32>(Y);
                PCommandList& List = Context.GetCommandList();
                List.SetDrawConstants(Constants);
                List.Dispatch(1, 1);
                List.CopyBuffer(ReadbackBuffer, 0, ResultBuffer, 0, sizeof(uint32));

                // Here, because the pass does not run without its pipeline. Objects whose pipeline is still being
                // created are missing, so it draws again in the next frame.
                if (Engine.GetPipelineCache().GetCreatingCount() > 0)
                {
                    return;
                }
                bRequested = false;
                Entities = Engine.GetRenderer().GetObjectEntities();
                FramesLeft = PDevice::FrameCount + 1;
            });
}
