#include "Benchmark.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/MaterialData.h"
#include "Asset/TextureData.h"
#include "Core/Math/Math.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Transform.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Paths.h"
#include "Launch/Benchmark.h"
#include "Launch/Engine.h"
#include "Launch/FreeCamera.h"
#include "Rendering/SampleRendering.h"
#include "SampleAssets.h"
#include "Scene/Light.h"
#include "Scene/MeshComponent.h"
#include "Scene/ModelSpawner.h"
#include "Scene/Scene.h"

#include <cstring>

namespace
{
constexpr const char* DefaultName = "Default";
constexpr const char* DefaultNoTaaName = "DefaultNoTaa";
constexpr const char* Boxes1000Name = "Boxes1000";
constexpr const char* Boxes10000Name = "Boxes10000";
constexpr const char* Boxes10000MovingName = "Boxes10000Moving";
constexpr const char* Boxes10000InsideName = "Boxes10000Inside";
constexpr const char* Materials1000Name = "Materials1000";
constexpr const char* Lights256Name = "Lights256";
constexpr const char* Skinned50Name = "Skinned50";
constexpr const char* Skinned50PausedName = "Skinned50Paused";

constexpr const char* SceneNames[] = {
    DefaultName,
    DefaultNoTaaName,
    Boxes1000Name,
    Boxes10000Name,
    Boxes10000MovingName,
    Boxes10000InsideName,
    Materials1000Name,
    Lights256Name,
    Skinned50Name,
    Skinned50PausedName,
};

// Not in the repository.
constexpr const char* SkinnedModelPath = "/Project/Content/Breakdance 1990.glb:Model/Breakdance 1990";

void PlaceCamera(PScene& Scene, PEntityHandle Camera, const PVector3& Location, float PitchDegrees)
{
    PTransform Transform;
    Transform.Translation = Location;
    Transform.Rotation = PFreeCamera::MakeRotation(0.0f, PMath::DegreesToRadians(PitchDegrees));
    Scene.SetTransform(Camera, Transform);
}

void SpawnBox(PScene& Scene, const PTransform& Transform, const PGuid& Material)
{
    const PEntityHandle Entity = Scene.CreateEntity("Box");
    Scene.SetTransform(Entity, Transform);
    Scene.AddComponent<PMeshComponent>(Entity, {PSampleAssets::BoxMesh, {{"Sides", Material}, {"Caps", Material}}});
}

// Two colors in a checker.
void CreateTexture(PEngine& Engine, const PGuid& Guid, PStringView Name, uint32 Color)
{
    constexpr int32 Size = 4;
    constexpr uint32 White = 0xFFFFFFFF;
    PArray<uint32> Pixels;
    for (int32 Index = 0; Index < Size * Size; ++Index)
    {
        Pixels.Add((Index / Size + Index) % 2 == 0 ? Color : White);
    }

    PTextureMip Mip;
    Mip.Width = Size;
    Mip.Height = Size;
    Mip.RowPitch = Size * sizeof(uint32);
    Mip.Size = static_cast<uint64>(Mip.RowPitch) * Size;
    PTextureData Data;
    Data.Width = Size;
    Data.Height = Size;
    Data.Format = PPixelFormat::R8G8B8A8UnormSrgb;
    Data.Mips.Add(Mip);
    Data.Bytes.SetNum(static_cast<int32>(Mip.Size));
    std::memcpy(Data.Bytes.GetData(), Pixels.GetData(), Mip.Size);

    PAssetInfo Info;
    Info.Guid = Guid;
    Info.Type = PTextureData::TypeName;
    Info.Name = PString(Name);
    Info.VirtualPath = PString::Format("/Project/Textures/{}", Name);
    Engine.GetAssetManager().CreateTexture(Info, Data);
}

void SpawnFloor(PScene& Scene, float Scale)
{
    constexpr float Thickness = 0.1f;
    constexpr float Top = 30.0f * Thickness;
    PTransform Transform;
    Transform.Translation = {0.0f, 0.0f, -Top};
    Transform.Scale = {Scale, Scale, Thickness};
    SpawnBox(Scene, Transform, PSampleAssets::GrayMaterial);
}

void SpawnSun(PScene& Scene)
{
    const PEntityHandle Sun = Scene.CreateEntity("Sun");
    PTransform Transform;
    Transform.Rotation = PFreeCamera::MakeRotation(PMath::DegreesToRadians(35.0f), PMath::DegreesToRadians(-50.0f));
    Scene.SetTransform(Sun, Transform);
    Scene.AddComponent<PDirectionalLightComponent>(Sun);
}

// In the middle of a grid around the origin.
PVector3 GetGridLocation(int32 Index, int32 RowCount, int32 ColumnCount, float Spacing)
{
    const float Row = static_cast<float>(Index / ColumnCount);
    const float Column = static_cast<float>(Index % ColumnCount);
    return {
        (Row - static_cast<float>(RowCount - 1) * 0.5f) * Spacing,
        (Column - static_cast<float>(ColumnCount - 1) * 0.5f) * Spacing,
        0.0f};
}
}

PBenchmark::PBenchmark(PStringView InName, const PPath& InOutputFile) : Name(InName), OutputFile(InOutputFile)
{
}

bool PBenchmark::IsEnabled() const
{
    return !Name.IsEmpty();
}

PResult<void> PBenchmark::CheckName() const
{
    PString Known;
    for (const char* SceneName : SceneNames)
    {
        if (Name == SceneName)
        {
            return {};
        }
        Known += PString::Format("{}{}", Known.IsEmpty() ? "" : ", ", SceneName);
    }
    return PError{PString::Format("No benchmark has the name '{}'. The names are {}", Name, Known)};
}

bool PBenchmark::UsesDefaultScene() const
{
    return Name == DefaultName || Name == DefaultNoTaaName;
}

PResult<void> PBenchmark::CreateScene(PEngine& Engine, PSampleRendering& Rendering, PEntityHandle Camera)
{
    PScene& Scene = Engine.GetScene();
    PSampleFeatures Features;
    if (UsesDefaultScene())
    {
        Features.bTaa = Name == DefaultName;
    }
    else if (Name == Skinned50Name || Name == Skinned50PausedName)
    {
        PlaceCamera(Scene, Camera, {-1300.0f, 0.0f, 700.0f}, -25.0f);
        const PResult<void> Created = CreateSkinnedModels(Engine);
        if (!Created.IsOk())
        {
            return Created;
        }
        Engine.SetPlayPaused(Name == Skinned50PausedName);
    }
    else
    {
        // Only the passes of the engine.
        Features = {false, false, false, false, false};
        if (Name == Lights256Name)
        {
            PlaceCamera(Scene, Camera, {0.0f, 0.0f, 400.0f}, -89.99f);
            CreateLights(Engine);
        }
        else if (Name == Boxes1000Name)
        {
            PlaceCamera(Scene, Camera, {0.0f, 0.0f, 2600.0f}, -89.99f);
            CreateBoxes(Engine, 25, 40, 100);
        }
        else if (Name == Materials1000Name)
        {
            PlaceCamera(Scene, Camera, {0.0f, 0.0f, 2600.0f}, -89.99f);
            CreateBoxes(Engine, 25, 40, 1000);
        }
        else if (Name == Boxes10000InsideName)
        {
            // In the middle of the boxes, so that the view has a part of them.
            PlaceCamera(Scene, Camera, {0.0f, 0.0f, 300.0f}, -30.0f);
            CreateBoxes(Engine, 80, 125, 10);
        }
        else
        {
            PlaceCamera(Scene, Camera, {0.0f, 0.0f, 7500.0f}, -89.99f);
            CreateBoxes(Engine, 80, 125, 10);
        }
    }
    Rendering.SetFeatures(Features);
    return {};
}

PResult<void> PBenchmark::Start(PEngine& Engine, const PSampleRendering& Rendering) const
{
    const PSampleFeatures Features = Rendering.GetFeatures();
    PJsonValue Details = PJsonValue::MakeObject();
    Details.Set("DepthPrepass", Features.bDepthPrepass && !Features.bGBuffer);
    Details.Set("GBuffer", Features.bGBuffer);
    Details.Set("Taa", Features.bTaa);
    Details.Set("ShadowMap", Features.bShadowMap);
    Details.Set("Ibl", Features.bIbl);

    // Without one, the IBL does nothing.
    Details.Set("HasPanorama", Rendering.HasPanorama(Engine));

    PBenchmarkDesc Desc;
    Desc.Name = Name;
    Desc.OutputFile = OutputFile.IsEmpty() ? PPaths::GetSavedDir() / "Benchmarks" / PPath(Name + ".json") : OutputFile;
    Desc.Details = Details;
    return Engine.StartBenchmark(Desc);
}

void PBenchmark::Update(PEngine& Engine)
{
    constexpr float RadiansPerFrame = 0.01f;
    constexpr int32 FramesPerTurn = 628;

    ++FrameCount;
    const float Angle = static_cast<float>(FrameCount % FramesPerTurn) * RadiansPerFrame;
    const PQuaternion Rotation = PQuaternion::MakeFromAxisAngle({0.0f, 0.0f, 1.0f}, Angle);
    PScene& Scene = Engine.GetScene();
    for (const PEntityHandle Box : MovingBoxes)
    {
        PTransform Transform = Scene.GetTransform(Box);
        Transform.Rotation = Rotation;
        Scene.SetTransform(Box, Transform);
    }
}

void PBenchmark::CreateBoxes(PEngine& Engine, int32 RowCount, int32 ColumnCount, int32 MaterialCount)
{
    constexpr uint64 MaterialGuidHigh = 0x8d21f6c03e5b4a97;
    constexpr float Spacing = 100.0f;
    const PArray<PGuid> Textures = Name == Materials1000Name ? CreateTextures(Engine) : PArray<PGuid>();

    for (int32 Index = 0; Index < MaterialCount; ++Index)
    {
        PAssetInfo Info;
        Info.Guid = {MaterialGuidHigh, static_cast<uint64>(Index) + 1};
        Info.Type = PMaterialData::TypeName;
        Info.Name = PString::Format("Benchmark{}", Index);
        Info.VirtualPath = PString::Format("/Project/Materials/{}", Info.Name);
        const double Red = static_cast<double>(Index + 1) / MaterialCount;
        PMaterialData Data = {"/Engine/Shaders/Surfaces/Standard.hlsl", {{"BaseColor", {Red, 0.5, 1.0 - Red, 1.0}}}};
        if (!Textures.IsEmpty())
        {
            Data.Values.Add({"Roughness", {Red}});
            Data.Values.Add({"BaseColorTexture", {}, {Textures[Index % Textures.Num()], {}}});
            Data.Values.Add({"EmissiveTexture", {}, {Textures[(Index + 1) % Textures.Num()], {}}});
        }
        Engine.GetAssetManager().CreateMaterial(Info, Data);
    }

    PScene& Scene = Engine.GetScene();
    for (int32 Index = 0; Index < RowCount * ColumnCount; ++Index)
    {
        PTransform Transform;
        Transform.Translation = GetGridLocation(Index, RowCount, ColumnCount, Spacing);

        // Mirrored objects need another pipeline.
        Transform.Scale.X = Index % 2 == 0 ? 1.0f : -1.0f;
        SpawnBox(Scene, Transform, {MaterialGuidHigh, static_cast<uint64>(Index % MaterialCount) + 1});
    }
    if (Name == Boxes10000MovingName)
    {
        MovingBoxes = Scene.GetRootEntities();
        for (int32 Index = MovingBoxes.Num() - 1; Index >= 0; --Index)
        {
            if (!Scene.FindComponent<PMeshComponent>(MovingBoxes[Index]))
            {
                MovingBoxes.RemoveAt(Index);
            }
        }
    }
    SpawnSun(Scene);
    Scene.AddComponent<PAmbientLightComponent>(Scene.CreateEntity("Ambient Light"));
}

PArray<PGuid> PBenchmark::CreateTextures(PEngine& Engine)
{
    constexpr uint64 TextureGuidHigh = 0x5c07e9a1d2b84f36;
    constexpr uint32 Colors[] = {
        0xFF2020E0, 0xFF20E020, 0xFFE02020, 0xFF20E0E0, 0xFFE020E0, 0xFFE0E020, 0xFF808080, 0xFF202020};
    PArray<PGuid> Textures;
    for (const uint32 Color : Colors)
    {
        const int32 Index = Textures.Num();
        Textures.Add({TextureGuidHigh, static_cast<uint64>(Index) + 1});
        CreateTexture(Engine, Textures[Index], PString::Format("Benchmark{}", Index), Color);
    }
    return Textures;
}

void PBenchmark::CreateLights(PEngine& Engine)
{
    constexpr int32 PointLightCount = 255;
    constexpr int32 ColumnCount = 16;
    constexpr float Spacing = 300.0f;

    // Fills the view.
    PScene& Scene = Engine.GetScene();
    SpawnFloor(Scene, 30.0f);
    SpawnSun(Scene);
    for (int32 Index = 0; Index < PointLightCount; ++Index)
    {
        const PEntityHandle Entity = Scene.CreateEntity("Point Light");
        PTransform Transform;
        Transform.Translation = {
            static_cast<float>(Index / ColumnCount) * Spacing,
            static_cast<float>(Index % ColumnCount - ColumnCount / 2) * Spacing,
            100.0f};
        Scene.SetTransform(Entity, Transform);
        PPointLightComponent Light;
        Light.Intensity = 20000.0f;
        Light.Range = 500.0f;
        Scene.AddComponent<PPointLightComponent>(Entity, Light);
    }
}

PResult<void> PBenchmark::CreateSkinnedModels(PEngine& Engine)
{
    constexpr int32 RowCount = 5;
    constexpr int32 ColumnCount = 10;
    constexpr float Spacing = 150.0f;

    // The editor does not start to play by itself.
    if (!Engine.IsPlaying())
    {
        return PError{"The benchmark plays animations, so it needs -game"};
    }
    const PAssetInfo* Model = Engine.GetAssetRegistry().FindByPath(SkinnedModelPath);
    if (!Model)
    {
        return PError{PString::Format("The benchmark needs {}, which is not in the repository", SkinnedModelPath)};
    }
    const PGuid ModelGuid = Model->Guid;
    PScene& Scene = Engine.GetScene();
    for (int32 Index = 0; Index < RowCount * ColumnCount; ++Index)
    {
        const PResult<PEntityHandle> Entity = PModelSpawner::Spawn(
            Scene, Engine.GetAssetRegistry(), Engine.GetAssetImportManager(), ModelGuid);
        if (!Entity.IsOk())
        {
            return PError{Entity.GetError()};
        }
        PTransform Transform = Scene.GetTransform(Entity.GetValue());
        Transform.Translation = GetGridLocation(Index, RowCount, ColumnCount, Spacing);
        Scene.SetTransform(Entity.GetValue(), Transform);
    }
    SpawnFloor(Scene, 50.0f);
    SpawnSun(Scene);
    Scene.AddComponent<PAmbientLightComponent>(Scene.CreateEntity("Ambient Light"));
    return {};
}
