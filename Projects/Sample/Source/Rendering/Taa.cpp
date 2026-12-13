#include "Rendering/Taa.h"

#include "Core/Math/Vector.h"
#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"
#include "Rendering/GBuffer.h"
#include "Rendering/SamplePassConstants.h"
#include "RHI/CommandList.h"

#include <imgui.h>

namespace
{
const PName PassName = "Taa";
const PName OutputName = "TaaOutput";
const PName HistoryName = "TaaHistory";

constexpr int32 JitterSampleCount = 8;

// Matches PDrawConstants in Taa.hlsl.
struct PTaaConstants
{
    uint32 ColorIndex;
    uint32 DepthIndex;
    uint32 VelocityIndex;
    uint32 HistoryIndex;
    float Weight;
};

// The Halton sequence, from 0 to 1. Index starts at 1.
float GetHalton(int32 Index, int32 Base)
{
    float Result = 0.0f;
    float Scale = 1.0f;
    for (; Index > 0; Index /= Base)
    {
        Scale /= static_cast<float>(Base);
        Result += Scale * static_cast<float>(Index % Base);
    }
    return Result;
}
}

void PTaa::Initialize(PEngine& Engine)
{
    PShaderDesc Desc;
    Desc.VirtualPath = "/Project/Shaders/Rendering/Taa.hlsl";
    Desc.EntryPoint = "PixelMain";
    Desc.Stage = PShaderStage::Pixel;
    Shader = Engine.GetShaderLibrary().Load(Desc);
    Engine.GetRenderExtensions().AddHook(
        PHook::BeforePostProcess,
        [this](PRenderGraph& Graph)
        {
            AddPass(Graph);
        });
}

void PTaa::ShowUi()
{
    ImGui::Checkbox("TAA", &bEnabled);
    ImGui::BeginDisabled(!bEnabled);
    ImGui::SliderFloat("Weight", &Weight, 0.01f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
}

void PTaa::Update(PEngine& Engine)
{
    // Without the pass, the jitter would only shake the picture.
    const bool bPassRuns = Engine.GetRenderGraphPool().IsPassEnabled(PassName) &&
                           Engine.GetShaderLibrary().GetShader(Shader).HasBytecode();
    PVector2 Jitter = {0.0f, 0.0f};
    if (bEnabled && bPassRuns)
    {
        SampleIndex = SampleIndex % JitterSampleCount + 1;
        Jitter = {GetHalton(SampleIndex, 2) - 0.5f, GetHalton(SampleIndex, 3) - 0.5f};
    }
    Engine.SetViewJitter(Jitter);
}

void PTaa::AddPass(PRenderGraph& Graph)
{
    if (!bEnabled)
    {
        return;
    }

    const PGraphTextureDesc Desc = Graph.GetTextureDesc(PSceneResource::SceneColor);
    bool bHistory = Graph.ImportPrevious(OutputName, HistoryName);
    if (bHistory)
    {
        // The last frame can be from before the window was resized.
        const PGraphTextureDesc& HistoryDesc = Graph.GetTextureDesc(HistoryName);
        bHistory = HistoryDesc.Width == Desc.Width && HistoryDesc.Height == Desc.Height;
    }

    // Not SceneColor, because what is kept is the texture after the last pass, with the post process in it.
    Graph.CreateTexture(OutputName, Desc);
    Graph.KeepTexture(OutputName);
    PRenderGraphPass& Pass = Graph.AddFullscreenPass(PassName, Shader);
    Pass.Read(PSceneResource::SceneColor).Read(PSceneResource::SceneDepth);
    PGBuffer::DeclareVelocityRead(Pass);
    if (bHistory)
    {
        Pass.Read(HistoryName);
    }
    Pass.Write(PSceneResource::SceneColor)
        .Write(OutputName)
        .Execute(
            [this, bHistory](PRenderGraphContext& Context)
            {
                PTaaConstants Constants;
                Constants.ColorIndex = Context.GetIndex(PSceneResource::SceneColor);
                Constants.DepthIndex = Context.GetIndex(PSceneResource::SceneDepth);
                Constants.VelocityIndex = PGBuffer::GetVelocityIndex(Context);
                Constants.HistoryIndex = bHistory ? Context.GetIndex(HistoryName) : PSamplePassConstants::InvalidIndex;
                Constants.Weight = Weight;
                Context.GetCommandList().SetDrawConstants(Constants);
            });
}
