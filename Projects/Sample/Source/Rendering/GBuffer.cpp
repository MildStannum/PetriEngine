#include "Rendering/GBuffer.h"

#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderGraph.h"
#include "Renderer/Renderer.h"
#include "Rendering/SamplePassConstants.h"

#include <imgui.h>

namespace
{
const PName NormalName = "GBufferNormal";
const PName VelocityName = "Velocity";

// Nothing can move this far. Matches HasVelocity() in GBufferData.hlsl.
constexpr PLinearColor NoVelocity = {65504.0f, 65504.0f, 0.0f, 0.0f};
}

void PGBuffer::Initialize(PEngine& Engine)
{
    PMeshPassDesc Desc;
    Desc.Name = "GBuffer";
    Desc.ShaderPath = "/Project/Shaders/Rendering/GBuffer.hlsl";
    MeshPass = Engine.GetRenderer().RegisterMeshPass(Desc);
}

void PGBuffer::ShowUi()
{
    ImGui::Checkbox("GBuffer", &bEnabled);
}

void PGBuffer::AddPass(PEngine& Engine, PRenderGraph& Graph)
{
    PGraphTextureDesc Desc;
    Desc.Width = Graph.GetTextureDesc(PSceneResource::SceneDepth).Width;
    Desc.Height = Graph.GetTextureDesc(PSceneResource::SceneDepth).Height;
    Desc.Format = PPixelFormat::R10G10B10A2Unorm;
    Graph.CreateTexture(NormalName, Desc);
    Desc.Format = PPixelFormat::R16G16Float;
    Desc.ClearColor = NoVelocity;
    Graph.CreateTexture(VelocityName, Desc);
    Graph.AddRasterPass("GBuffer")
        .Write(NormalName, PLoadAction::Clear)
        .Write(VelocityName, PLoadAction::Clear)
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

void PGBuffer::DeclareVelocityRead(PRenderGraphPass& Pass)
{
    Pass.ReadOptional(VelocityName);
}

uint32 PGBuffer::GetVelocityIndex(const PRenderGraphContext& Context)
{
    return Context.HasContent(VelocityName) ? Context.GetIndex(VelocityName) : PSamplePassConstants::InvalidIndex;
}
