#include "SampleApplication.h"

#include "Launch/Engine.h"
#include "RenderCore/ShaderCompiler.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "RHI/SwapChain.h"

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
constexpr PLinearColor BackgroundColor = {0.1f, 0.2f, 0.4f, 1.0f};

struct PTriangleConstants
{
    uint32 VertexBufferIndex;
    uint32 TextureIndex;
};

struct PBlitConstants
{
    uint32 SourceIndex;
};

PResult<PCompiledShader>
CompileShader(const PShaderCompiler& Compiler, const char* VirtualPath, const char* EntryPoint, PShaderStage Stage)
{
    PShaderCompileDesc Desc;
    Desc.VirtualPath = VirtualPath;
    Desc.EntryPoint = EntryPoint;
    Desc.Stage = Stage;
    return Compiler.Compile(Desc);
}

PShaderBytecode GetBytecode(const PResult<PCompiledShader>& Shader)
{
    const PArray<uint8>& Bytecode = Shader.GetValue().Bytecode;
    return {Bytecode.GetData(), static_cast<uint64>(Bytecode.Num())};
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
    const PShaderCompiler& Compiler = Engine.GetShaderCompiler();
    const PResult<PCompiledShader> TriangleVertex = CompileShader(
        Compiler, "/Project/Shaders/Triangle.hlsl", "VertexMain", PShaderStage::Vertex);
    const PResult<PCompiledShader> TrianglePixel = CompileShader(
        Compiler, "/Project/Shaders/Triangle.hlsl", "PixelMain", PShaderStage::Pixel);
    const PResult<PCompiledShader> BlitVertex = CompileShader(
        Compiler, "/Project/Shaders/Blit.hlsl", "VertexMain", PShaderStage::Vertex);
    const PResult<PCompiledShader> BlitPixel = CompileShader(
        Compiler, "/Project/Shaders/Blit.hlsl", "PixelMain", PShaderStage::Pixel);
    if (!TriangleVertex.IsOk() || !TrianglePixel.IsOk() || !BlitVertex.IsOk() || !BlitPixel.IsOk())
    {
        // The compiler has logged the details.
        return PError{"A shader does not compile"};
    }

    PDevice& Device = Engine.GetDevice();
    CreateSceneTextures(Device, Engine.GetSwapChain().GetWidth(), Engine.GetSwapChain().GetHeight());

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

    PGraphicsPipelineDesc TriangleDesc;
    TriangleDesc.VertexShader = GetBytecode(TriangleVertex);
    TriangleDesc.PixelShader = GetBytecode(TrianglePixel);
    TriangleDesc.ColorFormat = PPixelFormat::R16G16B16A16Float;
    TriangleDesc.DepthFormat = PPixelFormat::D32Float;
    TrianglePipeline = Device.CreateGraphicsPipeline(TriangleDesc, "Triangle");

    PGraphicsPipelineDesc BlitDesc;
    BlitDesc.VertexShader = GetBytecode(BlitVertex);
    BlitDesc.PixelShader = GetBytecode(BlitPixel);
    BlitDesc.ColorFormat = PPixelFormat::R8G8B8A8UnormSrgb;
    BlitDesc.CullMode = PCullMode::None;
    BlitPipeline = Device.CreateGraphicsPipeline(BlitDesc, "Blit");

    return {};
}

void PSampleApplication::Shutdown(PEngine& Engine)
{
    // Initialize() creates every resource or none.
    if (!SceneColor.IsValid())
    {
        return;
    }

    PDevice& Device = Engine.GetDevice();
    Device.DestroyTexture(SceneColor);
    Device.DestroyTexture(SceneDepth);
    Device.DestroyTexture(Checker);
    Device.DestroyBuffer(Vertices);
    Device.DestroyBuffer(Indices);
    Device.DestroyGraphicsPipeline(TrianglePipeline);
    Device.DestroyGraphicsPipeline(BlitPipeline);
}

void PSampleApplication::OnResize(PEngine& Engine, int32 Width, int32 Height)
{
    PDevice& Device = Engine.GetDevice();
    Device.DestroyTexture(SceneColor);
    Device.DestroyTexture(SceneDepth);
    CreateSceneTextures(Device, Width, Height);
}

void PSampleApplication::Update(PEngine&, float)
{
    ShowUi();
}

void PSampleApplication::Render(PEngine& Engine, PCommandList& List, PTextureHandle BackBuffer)
{
    PDevice& Device = Engine.GetDevice();

    if (!bUploaded)
    {
        List.UploadTexture(Checker, 0, CheckerPixels, 16);
        List.Transition(Checker, PTextureState::ShaderResource);
        List.UploadBuffer(Vertices, 0, VertexData, sizeof(VertexData));
        List.UploadBuffer(Indices, 0, IndexData, sizeof(IndexData));
        bUploaded = true;
    }

    const PUploadAllocation FrameConstants = Device.AllocateUpload(sizeof(Transform), PDevice::ConstantBufferAlignment);
    std::memcpy(FrameConstants.Data, Transform, sizeof(Transform));

    List.Transition(SceneColor, PTextureState::RenderTarget);
    List.Transition(SceneDepth, PTextureState::DepthWrite);
    List.ClearRenderTarget(SceneColor, BackgroundColor);
    List.ClearDepth(SceneDepth, 0.0f);
    List.SetRenderTargets(SceneColor, SceneDepth);

    PTriangleConstants TriangleConstants;
    TriangleConstants.VertexBufferIndex = Device.GetBuffer(Vertices).GetShaderResourceIndex();
    TriangleConstants.TextureIndex = Device.GetTexture(Checker).GetShaderResourceIndex();
    List.SetPipeline(TrianglePipeline);
    List.SetFrameConstants(FrameConstants.GpuAddress);
    List.SetDrawConstants(TriangleConstants);
    List.SetIndexBuffer(Indices);
    List.DrawIndexed(3);

    List.Transition(SceneColor, PTextureState::ShaderResource);
    List.SetRenderTargets(BackBuffer);

    PBlitConstants BlitConstants;
    BlitConstants.SourceIndex = Device.GetTexture(SceneColor).GetShaderResourceIndex();
    List.SetPipeline(BlitPipeline);
    List.SetDrawConstants(BlitConstants);
    List.Draw(3);
}

void PSampleApplication::CreateSceneTextures(PDevice& Device, int32 Width, int32 Height)
{
    PTextureDesc ColorDesc;
    ColorDesc.Width = Width;
    ColorDesc.Height = Height;
    ColorDesc.Format = PPixelFormat::R16G16B16A16Float;
    ColorDesc.Usage = PTextureUsage::RenderTarget | PTextureUsage::ShaderResource;
    ColorDesc.ClearColor = BackgroundColor;
    SceneColor = Device.CreateTexture(ColorDesc, "SceneColor");

    PTextureDesc DepthDesc = ColorDesc;
    DepthDesc.Format = PPixelFormat::D32Float;
    DepthDesc.Usage = PTextureUsage::DepthStencil | PTextureUsage::ShaderResource;
    SceneDepth = Device.CreateTexture(DepthDesc, "SceneDepth");
}
