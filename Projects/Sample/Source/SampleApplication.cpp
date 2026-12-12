#include "SampleApplication.h"

#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderParameters.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "Scene/Camera.h"
#include "Scene/Scene.h"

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

// Position in cm and color of each vertex, clockwise when seen along the forward axis.
constexpr float VertexData[] = {
    0.0f,   0.0f,  50.0f, 1.0f, 0.2f, 0.2f,
    0.0f,  50.0f, -50.0f, 0.2f, 1.0f, 0.2f,
    0.0f, -50.0f, -50.0f, 0.2f, 0.2f, 1.0f,
};
// clang-format on

constexpr uint16 IndexData[] = {0, 1, 2};

// Matches numthreads in Vignette.hlsl.
constexpr int32 VignetteGroupSize = 8;

struct PTriangleConstants
{
    uint32 VertexBufferIndex;
    uint32 TextureIndex;
};

struct PVignetteConstants
{
    uint32 ColorIndex;
    uint32 ParameterIndex;
};

PShaderHandle LoadShader(PEngine& Engine, const char* VirtualPath, const char* EntryPoint, PShaderStage Stage)
{
    PShaderDesc Desc;
    Desc.VirtualPath = VirtualPath;
    Desc.EntryPoint = EntryPoint;
    Desc.Stage = Stage;
    return Engine.GetShaderLibrary().Load(Desc);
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

    PScene& Scene = Engine.GetScene();
    Camera = Scene.CreateEntity("Camera");
    PTransform CameraTransform;
    CameraTransform.Translation = {-300.0f, 0.0f, 0.0f};
    Scene.SetTransform(Camera, CameraTransform);
    Scene.AddComponent<PCameraComponent>(Camera);
    Engine.SetViewCamera(Camera);
    Triangle = Scene.CreateEntity("Triangle");

    BackgroundShader = LoadShader(Engine, "/Project/Shaders/Background.hlsl", "PixelMain", PShaderStage::Pixel);
    VignetteShader = LoadShader(Engine, "/Project/Shaders/Vignette.hlsl", "ComputeMain", PShaderStage::Compute);
    Engine.GetRenderExtensions().AddHook(
        PHook::BeforePostProcess,
        [this, &Engine](PRenderGraph& Graph)
        {
            AddVignettePass(Engine, Graph);
        });

    return {};
}

void PSampleApplication::Shutdown(PEngine& Engine)
{
    PDevice& Device = Engine.GetDevice();
    Device.DestroyTexture(Checker);
    Device.DestroyBuffer(Vertices);
    Device.DestroyBuffer(Indices);
}

void PSampleApplication::Update(PEngine& Engine, float DeltaSeconds)
{
    FreeCamera.Update(Engine, Camera, DeltaSeconds);
    ShowUi(Engine);
}

void PSampleApplication::BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph)
{
    Graph.AddFullscreenPass("Background", BackgroundShader)
        .Write(PSceneResource::SceneColor)
        .Execute(
            [](PRenderGraphContext&)
            {
            });
    Graph.AddRasterPass("Triangle")
        .Write(PSceneResource::SceneColor)
        .Write(PSceneResource::SceneDepth)
        .Execute(
            [this, &Engine](PRenderGraphContext& Context)
            {
                DrawTriangle(Engine, Context);
            });
}

void PSampleApplication::ShowUi(PEngine& Engine)
{
    ImGui::ShowDemoWindow();

    static char Input[256] = "";
    if (ImGui::Begin("Gui Check"))
    {
        const ImGuiIO& Io = ImGui::GetIO();
        ImGui::Text("%.2f ms (%.0f FPS)", 1000.0f / Io.Framerate, Io.Framerate);
        const PVector3 Position = Engine.GetScene().GetTransform(Camera).Translation;
        ImGui::Text(
            "Camera: (%.0f, %.0f, %.0f)  %.0f cm/s", Position.X, Position.Y, Position.Z, FreeCamera.GetMoveSpeed());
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

void PSampleApplication::AddVignettePass(PEngine& Engine, PRenderGraph& Graph)
{
    Graph.AddComputePass("Vignette", VignetteShader)
        .ReadWrite(PSceneResource::SceneColor)
        .Execute(
            [this, &Engine](PRenderGraphContext& Context)
            {
                PVignetteConstants Constants;
                Constants.ColorIndex = Context.GetIndex(PSceneResource::SceneColor);
                const PGraphTextureDesc& Desc = Context.GetDesc(PSceneResource::SceneColor);
                PCommandList& List = Context.GetCommandList();
                Constants.ParameterIndex = Engine.GetShaderParameters().GetIndex(VignetteShader, List);
                List.SetDrawConstants(Constants);
                List.Dispatch(
                    (Desc.Width + VignetteGroupSize - 1) / VignetteGroupSize,
                    (Desc.Height + VignetteGroupSize - 1) / VignetteGroupSize);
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

    const PMatrix ObjectToWorld = Engine.GetScene().GetWorldMatrix(Triangle);
    const PUploadAllocation FrameConstants = Device.AllocateUpload(sizeof(PMatrix), PDevice::ConstantBufferAlignment);
    std::memcpy(FrameConstants.Data, &ObjectToWorld, sizeof(PMatrix));
    PTriangleConstants Constants;
    Constants.VertexBufferIndex = Device.GetBuffer(Vertices).GetShaderResourceIndex();
    Constants.TextureIndex = Device.GetTexture(Checker).GetShaderResourceIndex();

    List.SetPipeline(Pipeline);
    List.SetFrameConstants(FrameConstants.GpuAddress);
    List.SetDrawConstants(Constants);
    List.SetIndexBuffer(Indices);
    List.DrawIndexed(3);
}
