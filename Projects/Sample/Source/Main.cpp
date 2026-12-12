#include "Core/Log.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/Window.h"
#include "Gui/Gui.h"
#include "RenderCore/ShaderCompiler.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "RHI/RHILog.h"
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

int main()
{
    PPaths::SetProjectDir(PE_PROJECT_DIR);
    const PResult<void> LogFile = PLog::OpenFile(PPaths::GetLogDir() / PPath(PPaths::GetProjectName() + ".log"));
    if (!LogFile.IsOk())
    {
        PE_LOG(LogCore, Warning, "{}", LogFile.GetError());
    }
    PE_LOG(LogCore, Info, "Engine: {}", PPaths::GetEngineDir());
    PE_LOG(LogCore, Info, "Project: {}", PPaths::GetProjectDir());

    PWindowDesc WindowDesc;
    WindowDesc.Title = "Petri 샘플";
    const PUniquePtr<PWindow> Window = PUniquePtr<PWindow>::Make(WindowDesc);
    const PUniquePtr<PDevice> Device = PUniquePtr<PDevice>::Make(PDeviceDesc());

    PSwapChainDesc SwapChainDesc;
    SwapChainDesc.WindowHandle = Window->GetNativeHandle();
    SwapChainDesc.Width = Window->GetWidth();
    SwapChainDesc.Height = Window->GetHeight();
    const PUniquePtr<PSwapChain> SwapChain = PUniquePtr<PSwapChain>::Make(*Device, SwapChainDesc);
    const PUniquePtr<PGui> Gui = PUniquePtr<PGui>::Make(*Window, *Device);

    const PShaderCompiler Compiler;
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
        return 1;
    }

    PTextureHandle SceneColor;
    PTextureHandle SceneDepth;

    auto CreateSceneTextures = [&]()
    {
        PTextureDesc ColorDesc;
        ColorDesc.Width = SwapChain->GetWidth();
        ColorDesc.Height = SwapChain->GetHeight();
        ColorDesc.Format = PPixelFormat::R16G16B16A16Float;
        ColorDesc.Usage = PTextureUsage::RenderTarget | PTextureUsage::ShaderResource;
        ColorDesc.ClearColor = BackgroundColor;
        SceneColor = Device->CreateTexture(ColorDesc, "SceneColor");

        PTextureDesc DepthDesc = ColorDesc;
        DepthDesc.Format = PPixelFormat::D32Float;
        DepthDesc.Usage = PTextureUsage::DepthStencil | PTextureUsage::ShaderResource;
        SceneDepth = Device->CreateTexture(DepthDesc, "SceneDepth");
    };
    CreateSceneTextures();

    PTextureDesc CheckerDesc;
    CheckerDesc.Width = 4;
    CheckerDesc.Height = 4;
    CheckerDesc.Format = PPixelFormat::R8G8B8A8UnormSrgb;
    const PTextureHandle Checker = Device->CreateTexture(CheckerDesc, "Checker");

    PBufferDesc VertexDesc;
    VertexDesc.Size = sizeof(VertexData);
    VertexDesc.Stride = 24;
    VertexDesc.Usage = PBufferUsage::ShaderResource;
    const PBufferHandle Vertices = Device->CreateBuffer(VertexDesc, "TriangleVertices");

    PBufferDesc IndexDesc;
    IndexDesc.Size = sizeof(IndexData);
    IndexDesc.Stride = sizeof(IndexData[0]);
    const PBufferHandle Indices = Device->CreateBuffer(IndexDesc, "TriangleIndices");

    PGraphicsPipelineDesc TriangleDesc;
    TriangleDesc.VertexShader = GetBytecode(TriangleVertex);
    TriangleDesc.PixelShader = GetBytecode(TrianglePixel);
    TriangleDesc.ColorFormat = PPixelFormat::R16G16B16A16Float;
    TriangleDesc.DepthFormat = PPixelFormat::D32Float;
    const PPipelineHandle TrianglePipeline = Device->CreateGraphicsPipeline(TriangleDesc, "Triangle");

    PGraphicsPipelineDesc BlitDesc;
    BlitDesc.VertexShader = GetBytecode(BlitVertex);
    BlitDesc.PixelShader = GetBytecode(BlitPixel);
    BlitDesc.ColorFormat = PPixelFormat::R8G8B8A8UnormSrgb;
    BlitDesc.CullMode = PCullMode::None;
    const PPipelineHandle BlitPipeline = Device->CreateGraphicsPipeline(BlitDesc, "Blit");

    bool bUploaded = false;

    while (true)
    {
        Window->PumpMessages();
        if (!Window->IsOpen())
        {
            break;
        }
        if (Window->IsMinimized())
        {
            Window->WaitForMessage();
            continue;
        }

        if (SwapChain->Resize(Window->GetWidth(), Window->GetHeight()))
        {
            Device->DestroyTexture(SceneColor);
            Device->DestroyTexture(SceneDepth);
            CreateSceneTextures();
        }

        Gui->BeginFrame();
        ShowUi();

        PCommandList& List = Device->BeginFrame();

        if (!bUploaded)
        {
            List.UploadTexture(Checker, 0, CheckerPixels, 16);
            List.Transition(Checker, PTextureState::ShaderResource);
            List.UploadBuffer(Vertices, 0, VertexData, sizeof(VertexData));
            List.UploadBuffer(Indices, 0, IndexData, sizeof(IndexData));
            bUploaded = true;
        }

        const PUploadAllocation FrameConstants = Device->AllocateUpload(
            sizeof(Transform), PDevice::ConstantBufferAlignment);
        std::memcpy(FrameConstants.Data, Transform, sizeof(Transform));

        List.Transition(SceneColor, PTextureState::RenderTarget);
        List.Transition(SceneDepth, PTextureState::DepthWrite);
        List.ClearRenderTarget(SceneColor, BackgroundColor);
        List.ClearDepth(SceneDepth, 0.0f);
        List.SetRenderTargets(SceneColor, SceneDepth);

        PTriangleConstants TriangleConstants;
        TriangleConstants.VertexBufferIndex = Device->GetBuffer(Vertices).GetShaderResourceIndex();
        TriangleConstants.TextureIndex = Device->GetTexture(Checker).GetShaderResourceIndex();
        List.SetPipeline(TrianglePipeline);
        List.SetFrameConstants(FrameConstants.GpuAddress);
        List.SetDrawConstants(TriangleConstants);
        List.SetIndexBuffer(Indices);
        List.DrawIndexed(3);

        const PTextureHandle BackBuffer = SwapChain->GetCurrentBackBuffer();
        List.Transition(SceneColor, PTextureState::ShaderResource);
        List.Transition(BackBuffer, PTextureState::RenderTarget);
        List.SetRenderTargets(BackBuffer);

        PBlitConstants BlitConstants;
        BlitConstants.SourceIndex = Device->GetTexture(SceneColor).GetShaderResourceIndex();
        List.SetPipeline(BlitPipeline);
        List.SetDrawConstants(BlitConstants);
        List.Draw(3);
        Gui->Render(List, BackBuffer);
        List.Transition(BackBuffer, PTextureState::Common);

        Device->EndFrame();
        SwapChain->Present();
    }

    Device->DestroyTexture(SceneColor);
    Device->DestroyTexture(SceneDepth);
    Device->DestroyTexture(Checker);
    Device->DestroyBuffer(Vertices);
    Device->DestroyBuffer(Indices);
    Device->DestroyGraphicsPipeline(TrianglePipeline);
    Device->DestroyGraphicsPipeline(BlitPipeline);

    PE_LOG(LogRHI, Info, "Debug layer messages: {}", Device->GetDebugMessageCount());
    return 0;
}
