#include "SampleApplication.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/MeshData.h"
#include "Asset/ModelData.h"
#include "Core/Log.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderParameters.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "Scene/Camera.h"
#include "Scene/MeshComponent.h"
#include "Scene/ModelSpawner.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"

#include <imgui.h>

#include <cstring>

namespace
{
// Used instead of the checker made by code if the project has it.
constexpr const char* CheckerPath = "/Project/Content/Checker.png:Texture/Checker";

constexpr PLogCategory LogSample{"LogSample"};

constexpr const char* TriangleName = "Triangle";

constexpr uint32 White = 0xFFFFFFFF;
constexpr uint32 Black = 0xFF000000;

// clang-format off
constexpr uint32 CheckerPixels[] = {
    White, Black, White, Black,
    Black, White, Black, White,
    White, Black, White, Black,
    Black, White, Black, White,
};
// clang-format on

// Matches numthreads in Vignette.hlsl.
constexpr int32 VignetteGroupSize = 8;

struct PTriangleConstants
{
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

PTextureAssetHandle LoadChecker(PEngine& Engine)
{
    PAssetManager& Assets = Engine.GetAssetManager();
    if (const PAssetInfo* Imported = Engine.GetAssetRegistry().FindByPath(CheckerPath))
    {
        const PTextureAssetHandle Handle = Assets.LoadTexture(Imported->Guid);
        if (Handle.IsValid())
        {
            return Handle;
        }
    }

    PTextureMip Mip;
    Mip.Width = 4;
    Mip.Height = 4;
    Mip.RowPitch = 16;
    Mip.Size = sizeof(CheckerPixels);

    PTextureData Data;
    Data.Width = Mip.Width;
    Data.Height = Mip.Height;
    Data.Format = PPixelFormat::R8G8B8A8UnormSrgb;
    Data.Mips.Add(Mip);
    Data.Bytes.SetNum(sizeof(CheckerPixels));
    std::memcpy(Data.Bytes.GetData(), CheckerPixels, sizeof(CheckerPixels));

    PAssetInfo Info;
    Info.Guid = {0x5d0c6f1e9a3b4c27, 0x8e41b7d2f3650a98};
    Info.Type = PTextureData::TypeName;
    Info.Name = "Checker";
    Info.VirtualPath = "/Project/Textures/Checker";
    return Assets.CreateTexture(Info, Data);
}

PMeshAssetHandle CreateTriangle(PEngine& Engine)
{
    // Clockwise when seen along the forward axis.
    PMeshData Data;
    Data.Positions = {{0.0f, 0.0f, 50.0f}, {0.0f, 50.0f, -50.0f}, {0.0f, -50.0f, -50.0f}};
    Data.Normals = {{-1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}};
    Data.TexCoords = {{0.0f, 2.0f}, {2.0f, -2.0f}, {-2.0f, -2.0f}};
    Data.Colors = {{1.0f, 0.2f, 0.2f}, {0.2f, 1.0f, 0.2f}, {0.2f, 0.2f, 1.0f}};
    Data.Indices = {0, 1, 2};
    Data.Sections = {{"", 0, 3}};
    Data.BoundsMin = {0.0f, -50.0f, -50.0f};
    Data.BoundsMax = {0.0f, 50.0f, 50.0f};

    PAssetInfo Info;
    Info.Guid = {0x3f8a17c25be94d06, 0xa2d95e0b7c4168f3};
    Info.Type = PMeshData::TypeName;
    Info.Name = "Triangle";
    Info.VirtualPath = "/Project/Meshes/Triangle";
    return Engine.GetAssetManager().CreateMesh(Info, Data);
}

PPath GetSceneFile()
{
    return PPaths::GetProjectContentDir() / "Sample.pscene";
}

// Every model of the project, at the origin.
void SpawnModels(PEngine& Engine)
{
    const PAssetRegistry& Registry = Engine.GetAssetRegistry();
    for (const PAssetInfo& Info : Registry.GetAssets(PModelData::TypeName))
    {
        if (PStringView(Info.VirtualPath).StartsWith("/Project/"))
        {
            PModelSpawner::Spawn(Engine.GetScene(), Registry, Engine.GetAssetImportManager(), Info.Guid);
        }
    }
}
}

PResult<void> PSampleApplication::Initialize(PEngine& Engine)
{
    Checker = LoadChecker(Engine);
    TriangleMesh = CreateTriangle(Engine);

    TriangleKey.VertexShader = LoadShader(Engine, "/Project/Shaders/Triangle.hlsl", "VertexMain", PShaderStage::Vertex);
    TriangleKey.PixelShader = LoadShader(Engine, "/Project/Shaders/Triangle.hlsl", "PixelMain", PShaderStage::Pixel);
    TriangleKey.VertexLayout = PMeshAsset::GetVertexLayout();
    MeshKey.VertexShader = LoadShader(Engine, "/Project/Shaders/Mesh.hlsl", "VertexMain", PShaderStage::Vertex);
    MeshKey.PixelShader = LoadShader(Engine, "/Project/Shaders/Mesh.hlsl", "PixelMain", PShaderStage::Pixel);
    MeshKey.VertexLayout = PMeshAsset::GetVertexLayout();

    PScene& Scene = Engine.GetScene();
    Camera = Scene.CreateEntity("Camera");
    PTransform CameraTransform;
    CameraTransform.Translation = {-300.0f, 0.0f, 0.0f};
    Scene.SetTransform(Camera, CameraTransform);
    Scene.AddComponent<PCameraComponent>(Camera);
    Engine.SetViewCamera(Camera);
    LoadScene(Engine);
    LoadMeshes(Engine);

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
    Graph.AddRasterPass("Scene")
        .Write(PSceneResource::SceneColor)
        .Write(PSceneResource::SceneDepth)
        .Execute(
            [this, &Engine](PRenderGraphContext& Context)
            {
                DrawScene(Engine, Context);
            });
}

void PSampleApplication::LoadScene(PEngine& Engine)
{
    PScene& Scene = Engine.GetScene();
    const PPath File = GetSceneFile();
    if (!PFileSystem::Exists(File))
    {
        Triangle = Scene.CreateEntity(TriangleName);
        SpawnModels(Engine);
        return;
    }

    const PResult<PArray<PEntityHandle>> Roots = PSceneFile::Load(Scene, Engine.GetAssetRegistry(), File);
    if (!Roots.IsOk())
    {
        PE_LOG(LogSample, Error, "Failed to load the scene: {}", Roots.GetError());
        bSceneLoadFailed = true;
        return;
    }
    for (const PEntityHandle Root : Roots.GetValue())
    {
        if (Scene.GetName(Root) == TriangleName)
        {
            Triangle = Root;
            break;
        }
    }
}

// Without the camera, which the code makes.
void PSampleApplication::SaveScene(PEngine& Engine)
{
    const PScene& Scene = Engine.GetScene();
    PArray<PEntityHandle> Roots;
    for (const PEntityHandle Root : Scene.GetRootEntities())
    {
        if (Root != Camera)
        {
            Roots.Add(Root);
        }
    }

    const PPath File = GetSceneFile();
    const PResult<void> Saved = PSceneFile::Save(Scene, Engine.GetAssetRegistry(), Roots, File);
    if (Saved.IsOk())
    {
        PE_LOG(LogSample, Info, "Saved {}", File);
    }
    else
    {
        PE_LOG(LogSample, Error, "Failed to save the scene: {}", Saved.GetError());
    }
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
        ImGui::BeginDisabled(bSceneLoadFailed);
        if (ImGui::Button("Save Scene"))
        {
            SaveScene(Engine);
        }
        ImGui::EndDisabled();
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

void PSampleApplication::LoadMeshes(PEngine& Engine)
{
    Engine.GetScene().ForEachComponent<PMeshComponent>(
        [&Engine](PEntityHandle, const PMeshComponent& Component)
        {
            Engine.GetAssetManager().LoadMesh(Component.Mesh);
        });
}

void PSampleApplication::DrawScene(PEngine& Engine, PRenderGraphContext& Context)
{
    const PAssetManager& Assets = Engine.GetAssetManager();
    PScene& Scene = Engine.GetScene();
    if (Triangle.IsValid())
    {
        PTriangleConstants Constants;
        const PTextureHandle Texture = Assets.GetTexture(Checker).Texture;
        Constants.TextureIndex = Engine.GetDevice().GetTexture(Texture).GetShaderResourceIndex();
        Context.GetCommandList().SetDrawConstants(Constants);
        DrawMesh(Engine, Context, TriangleKey, TriangleMesh, Scene.GetWorldMatrix(Triangle));
    }
    Scene.ForEachComponent<PMeshComponent>(
        [&](PEntityHandle Entity, const PMeshComponent& Component)
        {
            const PMeshAssetHandle Mesh = Assets.FindMesh(Component.Mesh);
            if (Mesh.IsValid())
            {
                DrawMesh(Engine, Context, MeshKey, Mesh, Scene.GetWorldMatrix(Entity));
            }
        });
}

void PSampleApplication::DrawMesh(
    PEngine& Engine,
    PRenderGraphContext& Context,
    PGraphicsPipelineKey& Key,
    PMeshAssetHandle Mesh,
    const PMatrix& ObjectToWorld)
{
    Key.ColorFormat = Context.GetColorFormat();
    Key.DepthFormat = Context.GetDepthFormat();
    const PPipelineHandle Pipeline = Engine.GetPipelineCache().GetPipeline(Key);
    if (!Pipeline.IsValid())
    {
        return;
    }

    const PUploadAllocation FrameConstants = Engine.GetDevice().AllocateUpload(
        sizeof(PMatrix), PDevice::ConstantBufferAlignment);
    std::memcpy(FrameConstants.Data, &ObjectToWorld, sizeof(PMatrix));

    PCommandList& List = Context.GetCommandList();
    const PMeshAsset& Asset = Engine.GetAssetManager().GetMesh(Mesh);
    List.SetPipeline(Pipeline);
    List.SetFrameConstants(FrameConstants.GpuAddress);
    for (int32 Stream = 0; Stream < PMeshAsset::StreamCount; ++Stream)
    {
        List.SetVertexBuffer(Stream, Asset.VertexBuffers[Stream]);
    }
    List.SetIndexBuffer(Asset.IndexBuffer);
    List.DrawIndexed(Asset.IndexCount);
}
