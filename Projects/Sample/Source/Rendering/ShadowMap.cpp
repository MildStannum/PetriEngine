#include "Rendering/ShadowMap.h"

#include "Launch/Engine.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ViewConstants.h"
#include "Renderer/Renderer.h"
#include "Rendering/SamplePassConstants.h"
#include "Scene/Light.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <cmath>

namespace
{
const PName TextureName = "ShadowMap";

constexpr int32 MapSize = 2048;

// Away from the light, because depth is reverse-Z.
constexpr int32 DepthBias = -(1 << 12);
constexpr float SlopeScaledDepthBias = -2.0f;
}

void PShadowMap::Initialize(PEngine& Engine)
{
    PMeshPassDesc Desc;
    Desc.Name = "ShadowDepth";
    Desc.ShaderPath = "/Project/Shaders/Rendering/DepthOnly.hlsl";
    Desc.PixelShader = PMeshPassPixelShader::MaskedOnly;
    Desc.DepthBias = DepthBias;
    Desc.SlopeScaledDepthBias = SlopeScaledDepthBias;

    // Meshes between the light and the map have shadows too.
    Desc.bDepthClip = false;
    MeshPass = Engine.GetRenderer().RegisterMeshPass(Desc);
}

void PShadowMap::ShowUi()
{
    ImGui::Checkbox("Shadow Map", &bEnabled);
    ImGui::BeginDisabled(!bEnabled);
    ImGui::SliderFloat("Range", &Range, 100.0f, 20000.0f, "%.0f cm", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Normal Offset", &NormalOffset, 0.0f, 8.0f, "%.1f texels", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
}

void PShadowMap::AddPass(PEngine& Engine, PRenderGraph& Graph)
{
    if (!bEnabled)
    {
        return;
    }

    const PScene& Scene = Engine.GetScene();
    PEntityHandle Light;
    Scene.ForEachComponent<PDirectionalLightComponent>(
        [this, &Engine, &Light](PEntityHandle Entity, const PDirectionalLightComponent&)
        {
            const int32 Index = Engine.GetRenderer().FindLightIndex(Entity);
            if (!Light.IsValid() && Index != IndexNone)
            {
                Light = Entity;
                LightIndex = Index;
            }
        });
    if (!Light.IsValid())
    {
        return;
    }

    const PVector3 Center = Engine.GetViewConstants().CameraPosition;
    const PMatrix LightToWorld = MakeLightToWorld(Scene.GetWorldMatrix(Light), Center);
    const float NearPlane = -0.5f * Range;
    constexpr float ViewSize = static_cast<float>(MapSize);
    const PViewConstants View = PViewConstants::Make(
        LightToWorld, PMatrix::MakeOrthographic(Range, Range, NearPlane, -NearPlane), {ViewSize, ViewSize}, NearPlane);
    WorldToShadow = View.WorldToClip;

    PGraphTextureDesc Desc;
    Desc.Width = MapSize;
    Desc.Height = MapSize;
    Desc.Format = PPixelFormat::D32Float;
    Graph.CreateTexture(TextureName, Desc);
    Graph.AddRasterPass("ShadowDepth")
        .Write(TextureName, PLoadAction::Clear)
        .Execute(
            [this, &Engine, View](PRenderGraphContext& Context)
            {
                Context.SetViewConstants(View);
                PMeshDrawArgs Args;
                Args.Pass = MeshPass;
                Args.bCull = true;
                Args.CullWorldToClip = View.WorldToClip;
                Engine.GetRenderer().Draw(Context, Args);
            });
}

void PShadowMap::DeclareRead(PRenderGraphPass& Pass)
{
    Pass.ReadOptional(TextureName);
}

void PShadowMap::SetConstants(const PRenderGraphContext& Context, PSamplePassConstants& Constants) const
{
    if (!Context.HasContent(TextureName))
    {
        return;
    }
    Constants.WorldToShadow = WorldToShadow;
    Constants.ShadowMapIndex = Context.GetIndex(TextureName);
    Constants.ShadowLightIndex = static_cast<uint32>(LightIndex);
    Constants.ShadowNormalOffset = NormalOffset * Range / MapSize;
    Constants.ShadowTexelSize = 1.0f / MapSize;
}

PMatrix PShadowMap::MakeLightToWorld(const PMatrix& LightTransform, const PVector3& Center) const
{
    const PVector3 Right = LightTransform.TransformDirection(PVector3::Right).GetNormalized();
    const PVector3 Up = LightTransform.TransformDirection(PVector3::Up).GetNormalized();

    // Moves the map by whole texels, so that the edges of shadows do not flicker when the camera moves.
    const float TexelSize = Range / MapSize;
    const float X = PVector3::Dot(Center, Right);
    const float Y = PVector3::Dot(Center, Up);
    const PVector3 Position = Center + Right * (std::round(X / TexelSize) * TexelSize - X) +
                              Up * (std::round(Y / TexelSize) * TexelSize - Y);

    PMatrix LightToWorld = LightTransform;
    LightToWorld.M[3][0] = Position.X;
    LightToWorld.M[3][1] = Position.Y;
    LightToWorld.M[3][2] = Position.Z;
    return LightToWorld;
}
