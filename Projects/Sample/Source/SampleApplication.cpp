#include "SampleApplication.h"

#include "Launch/Engine.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

#include <imgui.h>

#include <cstring>

namespace
{
constexpr uint32 White = 0xFFFFFFFF;
constexpr uint32 Black = 0xFF000000;

// clang-format off
constexpr uint32 CheckerPixels[] = {
    White, Black, White, Black,
    Black, White, Black, White,
    White, Black, White, Black,
    Black, White, Black, White,
};

// Position in clip space and color of each vertex, clockwise.
constexpr float VertexData[] = {
     0.0f,  0.5f, 0.5f, 1.0f, 0.2f, 0.2f,
     0.5f, -0.5f, 0.5f, 0.2f, 1.0f, 0.2f,
    -0.5f, -0.5f, 0.5f, 0.2f, 0.2f, 1.0f,
};

// Row vectors, so the last row holds the translation.
constexpr float Transform[] = {
    1.0f,  0.0f, 0.0f, 0.0f,
    0.0f,  1.0f, 0.0f, 0.0f,
    0.0f,  0.0f, 1.0f, 0.0f,
    0.25f, 0.0f, 0.0f, 1.0f,
};
// clang-format on

constexpr uint16 IndexData[] = {0, 1, 2};

// Matches numthreads in Vignette.hlsl.
constexpr int32 VignetteGroupSize = 8;

constexpr PLinearColor BackgroundColor = {0.1f, 0.2f, 0.4f, 1.0f};

struct PSampleResource
{
    inline static const PName SceneColor = "SceneColor";
    inline static const PName SceneDepth = "SceneDepth";
};

struct PTriangleConstants
{
    uint32 VertexBufferIndex;
    uint32 TextureIndex;
};

struct PVignetteConstants
{
    uint32 ColorIndex;
};

struct PBlitConstants
{
    uint32 SourceIndex;
};

PShaderHandle LoadShader(PEngine& Engine, const char* VirtualPath, const char* EntryPoint, PShaderStage Stage)
{
    PShaderDesc Desc;
    Desc.VirtualPath = VirtualPath;
    Desc.EntryPoint = EntryPoint;
    Desc.Stage = Stage;
    return Engine.GetShaderLibrary().Load(Desc);
}

void ShowUi()
{
    ImGui::ShowDemoWindow();

    static char Input[256] = "";
    if (ImGui::Begin("Gui Check"))
    {
        const ImGuiIO& Io = ImGui::GetIO();
        ImGui::Text("%.2f ms (%.0f FPS)", 1000.0f / Io.Framerate, Io.Framerate);
        ImGui::TextUnformatted("한글 글자가 보입니다.");
        ImGui::InputText("Input", Input, sizeof(Input));
        const ImVec2 Min = ImGui::GetCursorScreenPos();
        const ImVec2 Size(128.0f, 64.0f);
        ImGui::GetWindowDrawList()->AddRectFilled(
            Min, ImVec2(Min.x + Size.x, Min.y + Size.y), IM_COL32(128, 128, 128, 255));
        ImGui::Dummy(Size);
    }
    ImGui::End();
}
}

PResult<void> PSampleApplication::Initialize(PEngine& Engine)
{
    PDevice& Device = Engine.GetDevice();

    PTextureDesc CheckerDesc;
    CheckerDesc.Width = 4;
    CheckerDesc.Height = 4;
    CheckerDesc.Format = PPixelFormat::R8G8B8A8UnormSrgb;
    Checker = Device.CreateTexture(CheckerDesc, "Checker");

    PBufferDesc VertexDesc;
    VertexDesc.Size = sizeof(VertexData);
    VertexDesc.Stride = 24;
    VertexDesc.Usage = PBufferUsage::ShaderResource;
    Vertices = Device.CreateBuffer(VertexDesc, "TriangleVertices");

    PBufferDesc IndexDesc;
    IndexDesc.Size = sizeof(IndexData);
    IndexDesc.Stride = sizeof(IndexData[0]);
    Indices = Device.CreateBuffer(IndexDesc, "TriangleIndices");

    TriangleKey.VertexShader = LoadShader(Engine, "/Project/Shaders/Triangle.hlsl", "VertexMain", PShaderStage::Vertex);
    TriangleKey.PixelShader = LoadShader(Engine, "/Project/Shaders/Triangle.hlsl", "PixelMain", PShaderStage::Pixel);

    VignetteShader = LoadShader(Engine, "/Project/Shaders/Vignette.hlsl", "ComputeMain", PShaderStage::Compute);
    BlitShader = LoadShader(Engine, "/Project/Shaders/Blit.hlsl", "PixelMain", PShaderStage::Pixel);

    return {};
}

void PSampleApplication::Shutdown(PEngine& Engine)
{
    PDevice& Device = Engine.GetDevice();
    Device.DestroyTexture(Checker);
    Device.DestroyBuffer(Vertices);
    Device.DestroyBuffer(Indices);
}

void PSampleApplication::Update(PEngine&, float)
{
    ShowUi();
}

void PSampleApplication::BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph)
{
    const PGraphTextureDesc& BackBufferDesc = Graph.GetTextureDesc(PFrameResource::BackBuffer);
    PGraphTextureDesc ColorDesc;
    ColorDesc.Width = BackBufferDesc.Width;
    ColorDesc.Height = BackBufferDesc.Height;
    ColorDesc.Format = PPixelFormat::R16G16B16A16Float;
    ColorDesc.ClearColor = BackgroundColor;
    Graph.CreateTexture(PSampleResource::SceneColor, ColorDesc);

    PGraphTextureDesc DepthDesc = ColorDesc;
    DepthDesc.Format = PPixelFormat::D32Float;
    Graph.CreateTexture(PSampleResource::SceneDepth, DepthDesc);

    Graph.AddRasterPass("Triangle")
        .Write(PSampleResource::SceneColor, PLoadAction::Clear)
        .Write(PSampleResource::SceneDepth, PLoadAction::Clear)
        .Execute(
            [this, &Engine](PRenderGraphContext& Context)
            {
                DrawTriangle(Engine, Context);
            });
    Graph.AddComputePass("Vignette", VignetteShader)
        .ReadWrite(PSampleResource::SceneColor)
        .Execute(
            [](PRenderGraphContext& Context)
            {
                PVignetteConstants Constants;
                Constants.ColorIndex = Context.GetIndex(PSampleResource::SceneColor);
                const PGraphTextureDesc& Desc = Context.GetDesc(PSampleResource::SceneColor);
                PCommandList& List = Context.GetCommandList();
                List.SetDrawConstants(Constants);
                List.Dispatch(
                    (Desc.Width + VignetteGroupSize - 1) / VignetteGroupSize,
                    (Desc.Height + VignetteGroupSize - 1) / VignetteGroupSize);
            });
    Graph.AddFullscreenPass("Blit", BlitShader)
        .Read(PSampleResource::SceneColor)
        .Write(PFrameResource::BackBuffer)
        .Execute(
            [](PRenderGraphContext& Context)
            {
                PBlitConstants Constants;
                Constants.SourceIndex = Context.GetIndex(PSampleResource::SceneColor);
                Context.GetCommandList().SetDrawConstants(Constants);
            });
}

void PSampleApplication::DrawTriangle(PEngine& Engine, PRenderGraphContext& Context)
{
    PDevice& Device = Engine.GetDevice();
    PCommandList& List = Context.GetCommandList();

    if (!bUploaded)
    {
        List.UploadTexture(Checker, 0, CheckerPixels, 16);
        List.Transition(Checker, PTextureState::ShaderResource);
        List.UploadBuffer(Vertices, 0, VertexData, sizeof(VertexData));
        List.UploadBuffer(Indices, 0, IndexData, sizeof(IndexData));
        bUploaded = true;
    }

    TriangleKey.ColorFormat = Context.GetColorFormat();
    TriangleKey.DepthFormat = Context.GetDepthFormat();
    const PPipelineHandle Pipeline = Engine.GetPipelineCache().GetPipeline(TriangleKey);

    // Invalid until the shaders compile for the first time.
    if (!Pipeline.IsValid())
    {
        return;
    }

    const PUploadAllocation FrameConstants = Device.AllocateUpload(sizeof(Transform), PDevice::ConstantBufferAlignment);
    std::memcpy(FrameConstants.Data, Transform, sizeof(Transform));
    PTriangleConstants Constants;
    Constants.VertexBufferIndex = Device.GetBuffer(Vertices).GetShaderResourceIndex();
    Constants.TextureIndex = Device.GetTexture(Checker).GetShaderResourceIndex();

    List.SetPipeline(Pipeline);
    List.SetFrameConstants(FrameConstants.GpuAddress);
    List.SetDrawConstants(Constants);
    List.SetIndexBuffer(Indices);
    List.DrawIndexed(3);
}
