#include "SelectionOutline.h"

#include "Core/Containers/Array.h"
#include "EditorSelection.h"
#include "Launch/Engine.h"
#include "RenderCore/RenderGraph.h"
#include "Renderer/Renderer.h"
#include "RHI/CommandList.h"
#include "Scene/MeshComponent.h"
#include "Scene/Scene.h"

#include <utility>

namespace
{
// Matches PDrawConstants in SelectionOutline.hlsl.
struct POutlineConstants
{
    uint32 MaskIndex;
};

void AddMeshEntities(const PScene& Scene, PEntityHandle Entity, PArray<PEntityHandle>& OutEntities)
{
    if (Scene.FindComponent<PMeshComponent>(Entity))
    {
        OutEntities.Add(Entity);
    }
    for (const PEntityHandle Child : Scene.GetChildren(Entity))
    {
        AddMeshEntities(Scene, Child, OutEntities);
    }
}
}

void PSelectionOutline::Initialize(PEngine& Engine)
{
    PMeshPassDesc Pass;
    Pass.Name = "EditorSelectionMask";
    Pass.ShaderPath = "/Engine/Shaders/Private/Editor/SelectionMask.hlsl";
    Pass.Materials = PMeshPassMaterials::Opaque | PMeshPassMaterials::Masked | PMeshPassMaterials::Translucent;
    Pass.bDepthTest = false;
    Pass.bDepthWrite = false;
    MaskPass = Engine.GetRenderer().RegisterMeshPass(Pass);

    PShaderDesc Shader;
    Shader.VirtualPath = "/Engine/Shaders/Private/Editor/SelectionOutline.hlsl";
    Shader.EntryPoint = "PixelMain";
    Shader.Stage = PShaderStage::Pixel;
    OutlineShader = Engine.GetShaderLibrary().Load(Shader);
}

void PSelectionOutline::AddPasses(PEngine& Engine, const PEditorSelection& Selection, PRenderGraph& Graph) const
{
    const PScene& Scene = Engine.GetScene();
    const PEntityHandle Entity = Selection.Get(Scene);
    PMeshDrawArgs Args;
    Args.Pass = MaskPass;
    if (Entity.IsValid())
    {
        AddMeshEntities(Scene, Entity, Args.Entities);
    }
    if (Args.Entities.IsEmpty())
    {
        return;
    }

    static const PName MaskTexture = "EditorSelectionMask";
    const PGraphTextureDesc& Target = Graph.GetTextureDesc(PFrameResource::BackBuffer);
    PGraphTextureDesc Desc;
    Desc.Width = Target.Width;
    Desc.Height = Target.Height;
    Desc.Format = PPixelFormat::R8Unorm;
    Graph.CreateTexture(MaskTexture, Desc);
    Graph.AddRasterPass("EditorSelectionMask")
        .Write(MaskTexture, PLoadAction::Clear)
        .Execute(
            [&Engine, Args = std::move(Args)](PRenderGraphContext& Context)
            {
                const PGraphTextureDesc& Size = Context.GetDesc(MaskTexture);
                Context.SetViewConstants(Engine.MakeViewConstants(Size.Width, Size.Height));
                Engine.GetRenderer().Draw(Context, Args);
            });
    Graph.AddFullscreenPass("EditorSelectionOutline", OutlineShader)
        .Read(MaskTexture)
        .Write(PFrameResource::BackBuffer)
        .SetBlend(PBlendDesc::AlphaBlend())
        .Execute(
            [](PRenderGraphContext& Context)
            {
                POutlineConstants Constants;
                Constants.MaskIndex = Context.GetIndex(MaskTexture);
                Context.GetCommandList().SetDrawConstants(Constants);
            });
}
