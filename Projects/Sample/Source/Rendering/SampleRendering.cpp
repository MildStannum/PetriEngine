#include "Rendering/SampleRendering.h"

#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ViewConstants.h"
#include "Renderer/Renderer.h"
#include "Rendering/SamplePassConstants.h"

#include <imgui.h>

void PSampleRendering::Initialize(PEngine& Engine)
{
    Engine.GetRenderer().RegisterShadingModel("Default", "/Project/Shaders/ShadingModels/SampleDefault.hlsl");
    DepthPrepass.Initialize(Engine);
    GBuffer.Initialize(Engine);
    ShadowMap.Initialize(Engine);
    Ibl.Initialize(Engine);
    Taa.Initialize(Engine);
    ReplaceMeshPass(Engine, PFramePass::Opaque, false);
    ReplaceMeshPass(Engine, PFramePass::Translucent, true);
}

void PSampleRendering::Shutdown(PEngine& Engine)
{
    Ibl.Shutdown(Engine);
}

void PSampleRendering::Update(PEngine& Engine)
{
    if (ImGui::Begin("Rendering", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        GBuffer.ShowUi();
        ImGui::BeginDisabled(GBuffer.IsEnabled());
        DepthPrepass.ShowUi();
        ImGui::EndDisabled();
        ImGui::Separator();
        ShadowMap.ShowUi();
        ImGui::Separator();
        Ibl.ShowUi(Engine);
        ImGui::Separator();
        Taa.ShowUi();
    }
    ImGui::End();
    Ibl.Update(Engine);
    Taa.Update(Engine);
}

void PSampleRendering::SetFeatures(const PSampleFeatures& Features)
{
    DepthPrepass.SetEnabled(Features.bDepthPrepass);
    GBuffer.SetEnabled(Features.bGBuffer);
    ShadowMap.SetEnabled(Features.bShadowMap);
    Ibl.SetEnabled(Features.bIbl);
    Taa.SetEnabled(Features.bTaa);
}

PSampleFeatures PSampleRendering::GetFeatures() const
{
    return {DepthPrepass.IsEnabled(), GBuffer.IsEnabled(), ShadowMap.IsEnabled(), Ibl.IsEnabled(), Taa.IsEnabled()};
}

bool PSampleRendering::HasPanorama(PEngine& Engine) const
{
    return Ibl.HasPanorama(Engine);
}

void PSampleRendering::BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph)
{
    if (GBuffer.IsEnabled())
    {
        GBuffer.AddPass(Engine, Graph);
    }
    else
    {
        DepthPrepass.AddPass(Engine, Graph);
    }
    ShadowMap.AddPass(Engine, Graph);
}

void PSampleRendering::AddSkyPass(PEngine& Engine, PRenderGraph& Graph)
{
    Ibl.AddBakePasses(Engine, Graph);
    Ibl.AddSkyPass(Graph);
}

void PSampleRendering::ReplaceMeshPass(PEngine& Engine, PName Name, bool bTranslucent)
{
    Engine.GetRenderExtensions().ReplacePass(
        Name,
        [this, &Engine, Name, bTranslucent](PRenderGraph& Graph)
        {
            PRenderGraphPass& Pass = Graph.AddRasterPass(Name);
            PShadowMap::DeclareRead(Pass);
            PIbl::DeclareRead(Pass);
            Pass.Write(PSceneResource::SceneColor)
                .Write(PSceneResource::SceneDepth)
                .Execute(
                    [this, &Engine, bTranslucent](PRenderGraphContext& Context)
                    {
                        PSamplePassConstants Constants;
                        ShadowMap.SetConstants(Context, Constants);
                        Ibl.SetConstants(Context, Constants);
                        Context.SetPassConstants(Constants);
                        const PViewConstants& View = Engine.GetViewConstants();
                        if (bTranslucent)
                        {
                            Engine.GetRenderer().DrawTranslucent(Context, View.WorldToClip, View.CameraPosition);
                        }
                        else
                        {
                            Engine.GetRenderer().DrawOpaque(Context, View.WorldToClip);
                        }
                    });
        });
}
