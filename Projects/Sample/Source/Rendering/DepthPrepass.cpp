#include "Rendering/DepthPrepass.h"

#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderGraph.h"
#include "Renderer/Renderer.h"

#include <imgui.h>

void PDepthPrepass::Initialize(PEngine& Engine)
{
    PMeshPassDesc Desc;
    Desc.Name = "DepthPrepass";
    Desc.ShaderPath = "/Project/Shaders/Rendering/DepthOnly.hlsl";
    Desc.PixelShader = PMeshPassPixelShader::MaskedOnly;
    MeshPass = Engine.GetRenderer().RegisterMeshPass(Desc);
}

void PDepthPrepass::ShowUi()
{
    ImGui::Checkbox("Depth Prepass", &bEnabled);
}

void PDepthPrepass::AddPass(PEngine& Engine, PRenderGraph& Graph)
{
    if (!bEnabled)
    {
        return;
    }
    Graph.AddRasterPass("DepthPrepass")
        .Write(PSceneResource::SceneDepth)
        .Execute(
            [this, &Engine](PRenderGraphContext& Context)
            {
                PMeshDrawArgs Args;
                Args.Pass = MeshPass;
                Args.bCull = true;
                Args.CullWorldToClip = Engine.GetViewConstants().WorldToClip;
                Engine.GetRenderer().Draw(Context, Args);
            });
}
