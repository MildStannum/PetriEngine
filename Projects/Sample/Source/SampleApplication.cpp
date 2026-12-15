#include "SampleApplication.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/AssetWatcher.h"
#include "Asset/EngineAssets.h"
#include "Asset/MeshData.h"
#include "Asset/ModelData.h"
#include "Core/Log.h"
#include "Core/Math/Math.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderParameters.h"
#include "Renderer/Renderer.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "SampleAssets.h"
#include "Scene/Camera.h"
#include "Scene/Light.h"
#include "Scene/MeshComponent.h"
#include "Scene/ModelSpawner.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <cmath>
#include <cstring>
#include <utility>

namespace
{
// Used instead of the checker made by code if the project has it.
constexpr const char* CheckerPath = "/Project/Content/Checker.png:Texture/Checker";

// The normal map of the gold box, if the project has it.
constexpr const char* BumpPath = "/Project/Content/Bump.png:Texture/Bump";

constexpr PLogCategory LogSample{"LogSample"};

constexpr const char* TriangleName = "Triangle";
constexpr const char* TurningBoxName = "Turning Box";
constexpr const char* SlidingBoxName = "Sliding Box";

constexpr PGuid BoxMesh = PSampleAssets::BoxMesh;
constexpr PGuid PanelMesh = {0xe4701b9d3c5a4f82, 0x96ad08f35c71be24};
constexpr PGuid OrangeStripes = {0x91d3f27c5e084ab6, 0x8a41c0d97be2356f};
constexpr PGuid BlueStripes = {0x47ae86b10f3c4d29, 0xad5f13e8706bc942};
constexpr PGuid Green = {0xe80b5c4d72914f03, 0x9c26d7fa31480be5};
constexpr PGuid Gold = {0x7c1e94b25ad34f68, 0x9b07e2c4136fd58a};
constexpr PGuid Coat = {0xa64fd1380b924e7d, 0x8c35e9f2760ad41b};
constexpr PGuid Fuzz = {0x1fb8e6527d034ac9, 0x95e07c3ab84d216f};
constexpr PGuid Holes = {0xc92d5e7a1f634b08, 0xa0f6841d3be9572c};
constexpr PGuid HolesTexture = {0x5b3a0d94e6c84172, 0xb81f7c25d9460ea3};
constexpr PGuid RedGlass = {0x73d9c41f82be4065, 0x8f12a6e70b5d39c4};
constexpr PGuid BlueGlass = {0x0ae8625bf7c14d93, 0xb36f94d21e805a7c};
constexpr PGuid Gray = PSampleAssets::GrayMaterial;
constexpr PGuid CheckerMaterial = {0x35f2a8d06e174b9c, 0xb7410dc95ae8f263};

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

void CreateTexture(PEngine& Engine, const PGuid& Guid, const char* Name, int32 Size, const uint32* Pixels)
{
    PTextureMip Mip;
    Mip.Width = Size;
    Mip.Height = Size;
    Mip.RowPitch = static_cast<uint32>(Size) * sizeof(uint32);
    Mip.Size = static_cast<uint64>(Mip.RowPitch) * Size;

    PTextureData Data;
    Data.Width = Size;
    Data.Height = Size;
    Data.Format = PPixelFormat::R8G8B8A8UnormSrgb;
    Data.Mips.Add(Mip);
    Data.Bytes.SetNum(static_cast<int32>(Mip.Size));
    std::memcpy(Data.Bytes.GetData(), Pixels, Mip.Size);

    PAssetInfo Info;
    Info.Guid = Guid;
    Info.Type = PTextureData::TypeName;
    Info.Name = Name;
    Info.VirtualPath = PString::Format("/Project/Textures/{}", Name);
    Engine.GetAssetManager().CreateTexture(Info, Data);
}

// White. The alpha grows from the center of each hole, so that the cutoff of a masked material sets the size.
void CreateHolesTexture(PEngine& Engine)
{
    constexpr int32 Size = 128;
    constexpr int32 HoleSize = 32;
    PArray<uint32> Pixels;
    for (int32 Y = 0; Y < Size; ++Y)
    {
        for (int32 X = 0; X < Size; ++X)
        {
            const PVector2 Offset(X % HoleSize + 0.5f - HoleSize * 0.5f, Y % HoleSize + 0.5f - HoleSize * 0.5f);
            const float Distance = std::hypot(Offset.X, Offset.Y) / (HoleSize * 0.5f);
            Pixels.Add(static_cast<uint32>(PMath::Min(Distance, 1.0f) * 255.0f) << 24 | 0x00FFFFFF);
        }
    }
    CreateTexture(Engine, HolesTexture, "Holes", Size, Pixels.GetData());
}

// Invalid if it is not imported yet.
PGuid FindImportedChecker(PEngine& Engine)
{
    const PAssetInfo* Imported = Engine.GetAssetRegistry().FindByPath(CheckerPath);
    return Imported && Engine.GetAssetManager().LoadTexture(Imported->Guid).IsValid() ? Imported->Guid : PGuid();
}

// The imported texture, or else one made by code.
PGuid LoadChecker(PEngine& Engine)
{
    const PGuid Imported = FindImportedChecker(Engine);
    if (Imported.IsValid())
    {
        return Imported;
    }
    const PGuid Guid = {0x5d0c6f1e9a3b4c27, 0x8e41b7d2f3650a98};
    CreateTexture(Engine, Guid, "Checker", 4, CheckerPixels);
    return Guid;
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
    Data.Sections = {{"", {}, 0, 3}};
    Data.BoundsMin = {0.0f, -50.0f, -50.0f};
    Data.BoundsMax = {0.0f, 50.0f, 50.0f};

    PAssetInfo Info;
    Info.Guid = {0x3f8a17c25be94d06, 0xa2d95e0b7c4168f3};
    Info.Type = PMeshData::TypeName;
    Info.Name = "Triangle";
    Info.VirtualPath = "/Project/Meshes/Triangle";
    return Engine.GetAssetManager().CreateMesh(Info, Data);
}

// A square whose texture is upright along V.
void AddFace(PMeshData& Data, const PVector3& Center, const PVector3& Normal, const PVector3& V, float Extent)
{
    const PVector3 U = PVector3::Cross(V, Normal);
    const uint32 First = static_cast<uint32>(Data.Positions.Num());
    for (const PVector2 Corner : {PVector2(-1.0f, -1.0f), {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}})
    {
        Data.Positions.Add(Center + (U * Corner.X + V * Corner.Y) * Extent);
        Data.Normals.Add(Normal);
        Data.TexCoords.Add({Corner.X * 0.5f + 0.5f, 0.5f - Corner.Y * 0.5f});
    }
    for (const uint32 Index : {0, 1, 2, 0, 2, 3})
    {
        Data.Indices.Add(First + Index);
    }
}

// A square with one side, which faces the start of the camera.
void CreatePanel(PEngine& Engine)
{
    constexpr float Extent = 30.0f;

    PMeshData Data;
    AddFace(Data, PVector3::Zero, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, Extent);
    Data.Sections = {{"Panel", {}, 0, 6}};
    Data.BoundsMin = {0.0f, -Extent, -Extent};
    Data.BoundsMax = {0.0f, Extent, Extent};
    Data.ComputeTangents();

    PAssetInfo Info;
    Info.Guid = PanelMesh;
    Info.Type = PMeshData::TypeName;
    Info.Name = "Panel";
    Info.VirtualPath = "/Project/Meshes/Panel";
    Engine.GetAssetManager().CreateMesh(Info, Data);
}

// A cube with the slots "Sides" and "Caps".
void CreateBox(PEngine& Engine)
{
    const PVector3 Up = {0.0f, 0.0f, 1.0f};
    const PVector3 Forward = {1.0f, 0.0f, 0.0f};
    const PVector3 Right = {0.0f, 1.0f, 0.0f};
    const PVector3 Faces[][2] = {
        {Forward, Up}, {-Forward, Up}, {Right, Up}, {-Right, Up}, {Up, Forward}, {-Up, Forward}};
    constexpr float Extent = 30.0f;

    PMeshData Data;
    for (const auto& [Normal, V] : Faces)
    {
        AddFace(Data, Normal * Extent, Normal, V, Extent);
    }
    Data.Sections = {{"Sides", {}, 0, 24}, {"Caps", {}, 24, 12}};
    Data.BoundsMin = {-Extent, -Extent, -Extent};
    Data.BoundsMax = {Extent, Extent, Extent};
    Data.ComputeTangents();

    PAssetInfo Info;
    Info.Guid = BoxMesh;
    Info.Type = PMeshData::TypeName;
    Info.Name = "Box";
    Info.VirtualPath = "/Project/Meshes/Box";
    Engine.GetAssetManager().CreateMesh(Info, Data);
}

PMaterialAssetHandle CreateMaterial(PEngine& Engine, const PGuid& Guid, const char* Name, const PMaterialData& Data)
{
    PAssetInfo Info;
    Info.Guid = Guid;
    Info.Type = PMaterialData::TypeName;
    Info.Name = Name;
    Info.VirtualPath = PString::Format("/Project/Materials/{}", Name);
    return Engine.GetAssetManager().CreateMaterial(Info, Data);
}

PEntityHandle SpawnMesh(
    PScene& Scene,
    const char* Name,
    const PVector3& Position,
    const PMeshComponent& Component,
    float Yaw = 0.5f,
    const PVector3& Scale = PVector3::One)
{
    const PEntityHandle Entity = Scene.CreateEntity(Name);
    PTransform Transform;
    Transform.Translation = Position;
    Transform.Rotation = PQuaternion::MakeFromAxisAngle({0.0f, 0.0f, 1.0f}, Yaw);
    Transform.Scale = Scale;
    Scene.SetTransform(Entity, Transform);
    Scene.AddComponent<PMeshComponent>(Entity, Component);
    return Entity;
}

void SpawnLights(PScene& Scene)
{
    const PEntityHandle Sun = Scene.CreateEntity("Sun");
    PTransform Transform;
    Transform.Rotation = PFreeCamera::MakeRotation(PMath::DegreesToRadians(35.0f), PMath::DegreesToRadians(-50.0f));
    Scene.SetTransform(Sun, Transform);
    Scene.AddComponent<PDirectionalLightComponent>(Sun);
    Scene.AddComponent<PAmbientLightComponent>(Scene.CreateEntity("Ambient Light"));

    // Where the camera sees its highlight on the gold box.
    const PEntityHandle Lamp = Scene.CreateEntity("Lamp");
    Transform = PTransform();
    Transform.Translation = {-150.0f, 30.0f, 90.0f};
    Scene.SetTransform(Lamp, Transform);
    PPointLightComponent Light;
    Light.Intensity = 20000.0f;
    Light.Range = 1000.0f;
    Scene.AddComponent<PPointLightComponent>(Lamp, Light);
}

bool HasLights(const PScene& Scene)
{
    bool bFound = false;
    const auto Find = [&bFound](PEntityHandle, const auto&)
    {
        bFound = true;
    };
    Scene.ForEachComponent<PDirectionalLightComponent>(Find);
    Scene.ForEachComponent<PPointLightComponent>(Find);
    Scene.ForEachComponent<PSpotLightComponent>(Find);
    Scene.ForEachComponent<PAmbientLightComponent>(Find);
    return bFound;
}

// The first one with the name among the entities and their descendants that scene files have, or an invalid handle.
PEntityHandle FindEntity(const PScene& Scene, const PArray<PEntityHandle>& Entities, PStringView Name)
{
    for (const PEntityHandle Entity : Entities)
    {
        if (Scene.IsTransient(Entity))
        {
            continue;
        }
        const PEntityHandle Found = Scene.GetName(Entity) == Name ? Entity
                                                                  : FindEntity(Scene, Scene.GetChildren(Entity), Name);
        if (Found.IsValid())
        {
            return Found;
        }
    }
    return PEntityHandle();
}

// Every model of the project, at the origin.
void SpawnModels(PEngine& Engine)
{
    const PAssetRegistry& Registry = Engine.GetAssetRegistry();
    for (const PAssetInfo& Info : Registry.GetAssets(PModelData::TypeName))
    {
        if (PStringView(Info.VirtualPath).StartsWith("/Project/"))
        {
            PAssetImportManager& ImportManager = Engine.GetAssetImportManager();
            PScene& Scene = Engine.GetScene();
            const PResult<PEntityHandle> Entity = PModelSpawner::Spawn(Scene, Registry, ImportManager, Info.Guid);
            if (!Entity.IsOk())
            {
                PE_LOG(LogSample, Error, "{}", Entity.GetError());
            }
        }
    }
}
}

PSampleApplication::PSampleApplication(const PBenchmark& InBenchmark) : Benchmark(InBenchmark)
{
}

PResult<void> PSampleApplication::Initialize(PEngine& Engine)
{
    if (Benchmark.IsEnabled())
    {
        const PResult<void> Checked = Benchmark.CheckName();
        if (!Checked.IsOk())
        {
            return Checked;
        }
    }
    CheckerTexture = LoadChecker(Engine);
    bImportedChecker = FindImportedChecker(Engine).IsValid();
    TriangleMesh = CreateTriangle(Engine);
    CreateBox(Engine);
    CreatePanel(Engine);
    Engine.GetRenderer().RegisterShadingModel("Toon", "/Project/Shaders/ShadingModels/Toon.hlsl");
    Rendering.Initialize(Engine);
    CreateMaterials(Engine);

    TriangleKey.VertexShader = LoadShader(Engine, "/Project/Shaders/Triangle.hlsl", "VertexMain", PShaderStage::Vertex);
    TriangleKey.PixelShader = LoadShader(Engine, "/Project/Shaders/Triangle.hlsl", "PixelMain", PShaderStage::Pixel);
    TriangleKey.VertexLayout = PMeshAsset::GetVertexLayout();

    PScene& Scene = Engine.GetScene();
    Camera = Scene.CreateEntity("Camera");
    PTransform CameraTransform;
    CameraTransform.Translation = {-300.0f, 0.0f, 0.0f};
    Scene.SetTransform(Camera, CameraTransform);
    Scene.AddComponent<PCameraComponent>(Camera);
    Scene.SetTransient(Camera, true);
    Engine.SetViewCamera(Camera);
    if (Benchmark.IsEnabled())
    {
        const PResult<void> Created = Benchmark.CreateScene(Engine, Rendering, Camera);
        if (!Created.IsOk())
        {
            return Created;
        }
        if (Benchmark.UsesDefaultScene())
        {
            bMoveBoxes = false;
            CreateDefaultScene(Engine);
            FindEntities(Scene);
        }
    }
    else
    {
        CreateScene(Engine);
    }

    BackgroundShader = LoadShader(Engine, "/Project/Shaders/Background.hlsl", "PixelMain", PShaderStage::Pixel);
    VignetteShader = LoadShader(Engine, "/Project/Shaders/Vignette.hlsl", "ComputeMain", PShaderStage::Compute);
    Engine.GetRenderExtensions().AddHook(
        PHook::BeforePostProcess,
        [this, &Engine](PRenderGraph& Graph)
        {
            AddVignettePass(Engine, Graph);
        });

    return Benchmark.IsEnabled() ? Benchmark.Start(Engine, Rendering) : PResult<void>();
}

void PSampleApplication::Shutdown(PEngine& Engine)
{
    Rendering.Shutdown(Engine);
}

void PSampleApplication::OnSceneChanged(PEngine& Engine, PSceneChange Change)
{
    FindEntities(Engine.GetScene());
    if (Change == PSceneChange::Replaced)
    {
        DefaultSceneFile = PPath();
        bSpawnsModels = false;
    }
}

void PSampleApplication::UpdatePlay(PEngine& Engine, float DeltaSeconds)
{
    StripesOffset = std::fmod(StripesOffset + DeltaSeconds * 0.5f, 1.0f);
    const double Offset = StripesOffset;
    Engine.GetAssetManager().SetMaterialValue(MovingStripes, "Offset", &Offset, 1);

    if (Benchmark.IsEnabled())
    {
        // The camera stays.
        return;
    }
    const PScene& Scene = Engine.GetScene();
    if (!std::exchange(bFollowsCamera, true) && Scene.IsAlive(Camera))
    {
        FreeCamera.SetForward(Scene.GetTransform(Camera).Rotation.GetForward());
    }
    FreeCamera.Update(Engine, Camera, DeltaSeconds);
    MoveBoxes(Engine.GetScene(), DeltaSeconds);
}

void PSampleApplication::Update(PEngine& Engine, float)
{
    if (!Engine.IsPlaying())
    {
        bFollowsCamera = false;
    }
    // A play in the editor runs on a copy of the scene, which the stop drops.
    const bool bPlayingInEditor = Engine.IsPlaying() && Engine.GetViewportTexture().IsValid();
    if (bSpawnsModels && Engine.GetAssetWatcher().HasCheckedOnce() && !bPlayingInEditor)
    {
        bSpawnsModels = false;
        SpawnModels(Engine);
    }
    const uint64 Revision = Engine.GetAssetRegistry().GetRevision();
    if (std::exchange(FoundRevision, Revision) != Revision)
    {
        FindImportedTextures(Engine);
    }

    // Each frame, because the texture can be unloaded at any time.
    Engine.GetAssetManager().LoadTexture(CheckerTexture);
    Benchmark.Update(Engine);
    ShowUi(Engine);
    Rendering.Update(Engine);
}

void PSampleApplication::BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph)
{
    // The sky clears what the background drew, so the graph culls the background when the sky is drawn.
    Graph.AddFullscreenPass("Background", BackgroundShader)
        .Write(PSceneResource::SceneColor)
        .Execute(
            [](PRenderGraphContext&)
            {
            });
    Rendering.AddSkyPass(Engine, Graph);
    Graph.AddRasterPass("Scene")
        .Write(PSceneResource::SceneColor)
        .Write(PSceneResource::SceneDepth)
        .Execute(
            [this, &Engine](PRenderGraphContext& Context)
            {
                DrawTriangle(Engine, Context);
            });

    // After the triangle, so that its depth keeps the meshes behind it out of the GBuffer.
    Rendering.BuildRenderGraph(Engine, Graph);
}

void PSampleApplication::CreateMaterials(PEngine& Engine)
{
    const char* StripesSurface = "/Project/Shaders/Surfaces/Stripes.hlsl";
    CreateMaterial(
        Engine,
        OrangeStripes,
        "OrangeStripes",
        {StripesSurface, {{"ColorA", {1.0, 0.35, 0.05}}, {"Count", {3.0}}}, "Toon"});
    MovingStripes = CreateMaterial(
        Engine, BlueStripes, "BlueStripes", {StripesSurface, {{"ColorA", {0.05, 0.3, 1.0}}, {"ColorB", {0.8}}}});

    const char* StandardSurface = "/Engine/Shaders/Surfaces/Standard.hlsl";
    CreateMaterial(Engine, Green, "Green", {StandardSurface, {{"BaseColor", {0.1, 0.6, 0.15, 1.0}}}});
    CreateMaterial(Engine, Gray, "Gray", {StandardSurface, {{"BaseColor", {0.4, 0.4, 0.4, 1.0}}}});
    PMaterialData GoldData = {
        StandardSurface, {{"BaseColor", {1.0, 0.77, 0.34, 1.0}}, {"Metallic", {1.0}}, {"Roughness", {0.35}}}};
    if (const PAssetInfo* Bump = Engine.GetAssetRegistry().FindByPath(BumpPath))
    {
        GoldData.Values.Add({"NormalTexture", {}, {Bump->Guid, {}}});
        bFoundBump = true;
    }
    CreateMaterial(Engine, Gold, "Gold", GoldData);

    const char* LayeredSurface = "/Engine/Shaders/Surfaces/StandardCoatFuzz.hlsl";
    CreateMaterial(
        Engine,
        Coat,
        "Coat",
        {LayeredSurface,
         {{"BaseColor", {0.7, 0.05, 0.04, 1.0}}, {"Roughness", {0.6}}, {"Coat", {1.0}}, {"CoatRoughness", {0.08}}}});
    CreateMaterial(
        Engine,
        Fuzz,
        "Fuzz",
        {LayeredSurface,
         {{"BaseColor", {0.08, 0.06, 0.25, 1.0}},
          {"Roughness", {0.9}},
          {"FuzzColor", {0.6, 0.55, 0.8}},
          {"FuzzRoughness", {0.4}}}});
    CreateHolesTexture(Engine);
    PMaterialData HolesData = {
        StandardSurface, {{"BaseColor", {0.1, 0.6, 0.6, 1.0}}, {"BaseColorTexture", {}, {HolesTexture, {}}}}};
    HolesData.BlendMode = PBlendMode::Masked;
    HolesData.bTwoSided = true;
    CreateMaterial(Engine, Holes, "Holes", HolesData);

    PMaterialData GlassData = {StandardSurface, {{"BaseColor", {0.9, 0.08, 0.05, 0.5}}, {"Roughness", {0.3}}}};
    GlassData.BlendMode = PBlendMode::Translucent;
    GlassData.bTwoSided = true;
    CreateMaterial(Engine, RedGlass, "RedGlass", GlassData);
    GlassData.Values[0].Components = {0.05, 0.15, 0.9, 0.5};
    CreateMaterial(Engine, BlueGlass, "BlueGlass", GlassData);
    CreateMaterial(
        Engine,
        CheckerMaterial,
        "Checker",
        {StandardSurface, {{"BaseColor", {1.0, 0.8, 0.3, 1.0}}, {"BaseColorTexture", {}, {CheckerTexture, {}}}}});
}

void PSampleApplication::FindImportedTextures(PEngine& Engine)
{
    PAssetManager& Assets = Engine.GetAssetManager();
    const PGuid Checker = bImportedChecker ? PGuid() : FindImportedChecker(Engine);
    if (Checker.IsValid())
    {
        bImportedChecker = true;
        CheckerTexture = Checker;
        Assets.SetMaterialTexture(Assets.FindMaterial(CheckerMaterial), "BaseColorTexture", Checker);
    }
    const PAssetInfo* Bump = bFoundBump ? nullptr : Engine.GetAssetRegistry().FindByPath(BumpPath);
    if (Bump)
    {
        bFoundBump = true;
        Assets.SetMaterialTexture(Assets.FindMaterial(Gold), "NormalTexture", Bump->Guid);
    }
}

void PSampleApplication::CreateScene(PEngine& Engine)
{
    PScene& Scene = Engine.GetScene();
    const PPath SceneFile = PPaths::GetProjectContentDir() / "Sample.pscene";
    if (PFileSystem::Exists(SceneFile))
    {
        const PResult<void> Loaded = Engine.LoadScene(SceneFile);
        if (!Loaded.IsOk())
        {
            PE_LOG(LogSample, Error, "Failed to load the scene: {}", Loaded.GetError());
        }
        else if (!HasLights(Scene))
        {
            SpawnLights(Scene);
            PE_LOG(LogSample, Info, "Added a sun and an ambient light, because the scene file has no lights");
        }
    }
    else
    {
        CreateDefaultScene(Engine);
        FindEntities(Scene);
        DefaultSceneFile = SceneFile;
    }
}

void PSampleApplication::CreateDefaultScene(PEngine& Engine)
{
    PScene& Scene = Engine.GetScene();
    Scene.CreateEntity(TriangleName);
    SpawnMesh(Scene, "Orange Box", {0.0f, -130.0f, -60.0f}, {BoxMesh, {{"Sides", OrangeStripes}, {"Caps", Green}}});
    SpawnMesh(Scene, "Blue Box", {0.0f, 130.0f, -60.0f}, {BoxMesh, {{"Sides", BlueStripes}, {"Caps", Green}}});
    SpawnMesh(Scene, "Checker Box", {0.0f, 0.0f, -110.0f}, {BoxMesh, {{"Sides", CheckerMaterial}, {"Caps", Green}}});
    SpawnMesh(Scene, "Gold Box", {0.0f, 130.0f, 60.0f}, {BoxMesh, {{"Sides", Gold}, {"Caps", Gold}}});
    SpawnMesh(Scene, "Fuzz Box", {0.0f, 0.0f, 110.0f}, {BoxMesh, {{"Sides", Fuzz}, {"Caps", Fuzz}}});

    // In front of the orange box, which is seen through the holes.
    SpawnMesh(Scene, "Masked Box", {-100.0f, -125.0f, -15.0f}, {BoxMesh, {{"Sides", Holes}, {"Caps", Holes}}});

    // One behind the other, and both in front of the gold box and the blue box.
    SpawnMesh(Scene, "Red Panel", {-90.0f, 130.0f, -5.0f}, {PanelMesh, {{"Panel", RedGlass}}}, 0.0f);
    SpawnMesh(Scene, "Blue Panel", {-50.0f, 115.0f, 10.0f}, {PanelMesh, {{"Panel", BlueGlass}}}, 0.0f);

    // Turned so that the camera sees the highlight of the lamp.
    SpawnMesh(Scene, "Coat Box", {0.0f, -130.0f, 60.0f}, {BoxMesh, {{"Sides", Coat}, {"Caps", Coat}}}, -0.61f);

    // Under the checker box, which touches it.
    SpawnMesh(
        Scene,
        "Floor",
        {0.0f, 0.0f, -143.0f},
        {BoxMesh, {{"Sides", Gray}, {"Caps", Gray}}},
        0.0f,
        {20.0f, 20.0f, 0.1f});

    // MoveBoxes() moves them.
    const PVector3 HalfSize = {0.5f, 0.5f, 0.5f};
    SpawnMesh(
        Scene,
        TurningBoxName,
        {-40.0f, 65.0f, -110.0f},
        {BoxMesh, {{"Sides", CheckerMaterial}, {"Caps", Green}}},
        0.0f,
        HalfSize);
    SpawnMesh(
        Scene,
        SlidingBoxName,
        {-60.0f, 0.0f, -50.0f},
        {BoxMesh, {{"Sides", CheckerMaterial}, {"Caps", Green}}},
        0.0f,
        HalfSize);
    if (!Benchmark.IsEnabled())
    {
        // The models can be imported after the start.
        bSpawnsModels = !Engine.GetAssetWatcher().HasCheckedOnce();
        if (!bSpawnsModels)
        {
            SpawnModels(Engine);
        }
    }
    SpawnLights(Scene);
}

void PSampleApplication::FindEntities(const PScene& Scene)
{
    const auto Find = [&Scene](PEntityHandle& Entity, const char* Name)
    {
        if (!Scene.IsAlive(Entity))
        {
            Entity = FindEntity(Scene, Scene.GetRootEntities(), Name);
        }
    };
    Find(Triangle, TriangleName);
    Find(TurningBox, TurningBoxName);
    Find(SlidingBox, SlidingBoxName);
}

void PSampleApplication::SaveScene(PEngine& Engine)
{
    const PPath& File = Engine.GetSceneFile();
    const PResult<void> Saved = Engine.SaveScene(File.IsEmpty() ? DefaultSceneFile : File);
    if (!Saved.IsOk())
    {
        PE_LOG(LogSample, Error, "Failed to save the scene: {}", Saved.GetError());
    }
}

void PSampleApplication::MoveBoxes(PScene& Scene, float DeltaSeconds)
{
    constexpr float SlideDistance = 60.0f;

    if (!bMoveBoxes)
    {
        return;
    }
    BoxSeconds += DeltaSeconds;
    if (Scene.IsAlive(TurningBox))
    {
        PTransform Transform = Scene.GetTransform(TurningBox);
        Transform.Rotation = PQuaternion::MakeFromAxisAngle({0.0f, 0.0f, 1.0f}, BoxSeconds);
        Scene.SetTransform(TurningBox, Transform);
    }
    if (Scene.IsAlive(SlidingBox))
    {
        PTransform Transform = Scene.GetTransform(SlidingBox);
        Transform.Translation.Y = SlideDistance * std::sin(BoxSeconds);
        Scene.SetTransform(SlidingBox, Transform);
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

        // The editor would take the scene back, but not the file.
        const bool bPlayingInEditor = Engine.IsPlaying() && Engine.GetViewportTexture().IsValid();
        const bool bHasFile = !Engine.GetSceneFile().IsEmpty() || !DefaultSceneFile.IsEmpty();
        ImGui::BeginDisabled(!bHasFile || bPlayingInEditor);
        if (ImGui::Button("Save Scene"))
        {
            SaveScene(Engine);
        }
        ImGui::EndDisabled();
        ImGui::Checkbox("Move Boxes", &bMoveBoxes);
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
    if (!Engine.GetScene().IsAlive(Triangle))
    {
        return;
    }

    Context.SetTargetFormats(TriangleKey);
    const PPipelineHandle Pipeline = Engine.GetPipelineCache().GetPipeline(TriangleKey);

    // Invalid until the shaders compile for the first time.
    if (!Pipeline.IsValid())
    {
        return;
    }

    PDevice& Device = Engine.GetDevice();
    const PAssetManager& Assets = Engine.GetAssetManager();
    const PMatrix ObjectToWorld = Engine.GetScene().GetWorldMatrix(Triangle);
    const PUploadAllocation ObjectConstants = Device.AllocateUpload(sizeof(PMatrix), PDevice::ConstantBufferAlignment);
    std::memcpy(ObjectConstants.Data, &ObjectToWorld, sizeof(PMatrix));
    PTriangleConstants Constants;
    const PTextureAssetHandle Checker = Assets.FindTexture(CheckerTexture);
    const PTextureAsset& Texture = Assets.GetTexture(
        Checker.IsValid() ? Checker : Assets.FindTexture(PEngineAssets::WhiteTexture));
    Constants.TextureIndex = Device.GetTexture(Texture.Texture).GetShaderResourceIndex();

    PCommandList& List = Context.GetCommandList();
    const PMeshAsset& Mesh = Assets.GetMesh(TriangleMesh);
    List.SetPipeline(Pipeline);
    List.SetFrameConstants(ObjectConstants.GpuAddress);
    List.SetDrawConstants(Constants);
    for (int32 Stream = 0; Stream < PMeshAsset::StreamCount; ++Stream)
    {
        List.SetVertexBuffer(Stream, Mesh.VertexBuffers[Stream]);
    }
    List.SetVertexBuffer(PMeshAsset::PrevPositionStream, Mesh.VertexBuffers[0]);
    List.SetIndexBuffer(Mesh.IndexBuffer);
    List.DrawIndexed(Mesh.IndexCount);
}
