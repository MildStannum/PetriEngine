#include "RenderedThumbnails.h"

#include "Asset/AssetImportManager.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/AssetWatcher.h"
#include "Asset/EngineAssets.h"
#include "Asset/MaterialData.h"
#include "Asset/MeshData.h"
#include "Asset/ModelData.h"
#include "Asset/SkeletonData.h"
#include "Asset/TextureData.h"
#include "Core/Async/JobQueue.h"
#include "Core/Math/Math.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Transform.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/BinaryStream.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "EditorLog.h"
#include "Launch/Engine.h"
#include "RenderCore/FrameConstants.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/RenderGraph.h"
#include "Renderer/Renderer.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"
#include "Scene/Camera.h"
#include "Scene/Light.h"
#include "Scene/MeshComponent.h"
#include "Scene/ModelSpawner.h"
#include "Scene/Scene.h"
#include "Scene/SkeletonComponent.h"

#include <utility>

namespace
{
constexpr const char* DefaultShadingModelPath = "/Engine/Shaders/ShadingModels/Default.hlsl";

// Where the picture is seen from. 0 is in front of the asset, and positive angles are to its right and above it.
constexpr float ViewYawDegrees = 30.0f;
constexpr float ViewPitchDegrees = 20.0f;
constexpr float ViewFovDegrees = 30.0f;

// 1 is the distance at which the asset fills the picture.
constexpr float ViewDistanceScale = 1.08f;

// Where the light comes from.
constexpr float LightYawDegrees = 60.0f;
constexpr float LightPitchDegrees = 45.0f;

// In lux and in nit, for the default exposure of cameras.
constexpr float LightIlluminance = 100000.0f;
constexpr float AmbientLuminance = 10000.0f;

// Linear, before the tone mapping.
constexpr PLinearColor BackgroundColor = {0.03f, 0.03f, 0.035f, 1.0f};

// The picture is drawn this much larger. The filter of the output shader then mixes 2 x 2 pixels.
constexpr int32 Supersampling = 2;

// Matches PDrawConstants in Output.hlsl.
struct POutputConstants
{
    uint32 SourceIndex;
};

// Matches PDrawConstants in ThumbnailRead.hlsl.
struct PReadConstants
{
    uint32 SourceIndex;
    uint32 ResultIndex;
    uint32 Size;
};

// "PTHB" at the start of a file.
constexpr uint32 FileMagic = 0x42485450;
constexpr int32 PixelByteCount = PRenderedThumbnails::Size * PRenderedThumbnails::Size * 4;

// Their files are the same in every project, so FileVersion stands for them.
bool IsEngineAsset(const PGuid& Guid)
{
    for (const PGuid& Asset :
         {PEngineAssets::WhiteTexture,
          PEngineAssets::BlackTexture,
          PEngineAssets::NormalTexture,
          PEngineAssets::DefaultMaterial,
          PEngineAssets::SphereMesh})
    {
        if (Asset == Guid)
        {
            return true;
        }
    }
    return false;
}

// The rotation of something that looks back from there.
PQuaternion MakeRotation(float YawDegrees, float PitchDegrees)
{
    return PQuaternion::MakeFromAxisAngle(PVector3::Right, PMath::DegreesToRadians(PitchDegrees)) *
           PQuaternion::MakeFromAxisAngle(PVector3::Up, PMath::DegreesToRadians(YawDegrees) + PMath::Pi);
}
}

PRenderedThumbnails::PRenderedThumbnails() = default;

PRenderedThumbnails::~PRenderedThumbnails() = default;

void PRenderedThumbnails::Initialize(PEngine& Engine)
{
    PipelineCache = &Engine.GetPipelineCache();
    Device = &Engine.GetDevice();
    JobQueue = &Engine.GetJobQueue();
    Directory = PPaths::GetSavedDir() / PPath("Thumbnails");
    const PResult<void> Created = PFileSystem::CreateDirectories(Directory);
    if (!Created.IsOk())
    {
        PE_LOG(LogEditor, Warning, "Thumbnails are not kept: {}", Created.GetError());
    }
    Renderer = PUniquePtr<PRenderer>::Make(
        Engine.GetDevice(), Engine.GetShaderLibrary(), Engine.GetPipelineCache(), Engine.GetAssetManager());
    for (const PShadingModel& Model : Engine.GetRenderer().GetShadingModels())
    {
        Renderer->RegisterShadingModel(Model.Name, DefaultShadingModelPath);
    }

    PShaderDesc Output;
    Output.VirtualPath = "/Engine/Shaders/Private/Output.hlsl";
    Output.EntryPoint = "PixelMain";
    Output.Stage = PShaderStage::Pixel;
    OutputShader = Engine.GetShaderLibrary().Load(Output);

    PShaderDesc Read;
    Read.VirtualPath = "/Engine/Shaders/Private/Editor/ThumbnailRead.hlsl";
    Read.EntryPoint = "ComputeMain";
    Read.Stage = PShaderStage::Compute;
    ReadShader = Engine.GetShaderLibrary().Load(Read);

    PBufferDesc Buffer;
    Buffer.Size = PixelByteCount;
    Buffer.Usage = PBufferUsage::UnorderedAccess;
    ResultBuffer = Device->CreateBuffer(Buffer, "Thumbnail Pixels");
    Buffer.Usage = PBufferUsage::None;
    Buffer.bCpuReadable = true;
    for (int32 Index = 0; Index < MaxWriteCount; ++Index)
    {
        FreeReadbackBuffers.Add(Device->CreateBuffer(Buffer, "Thumbnail Readback"));
    }

    Scene = PUniquePtr<PScene>::Make();
    const PEntityHandle Light = Scene->CreateEntity("Light");
    PTransform Transform;
    Transform.Rotation = MakeRotation(LightYawDegrees, LightPitchDegrees);
    Scene->SetTransform(Light, Transform);
    Scene->AddComponent<PDirectionalLightComponent>(Light).Illuminance = LightIlluminance;
    Scene->AddComponent<PAmbientLightComponent>(Light).Luminance = AmbientLuminance;
}

void PRenderedThumbnails::Shutdown(PEngine& Engine)
{
    for (const auto& [Guid, Entry] : Entries)
    {
        if (Entry.Texture.IsValid())
        {
            Engine.GetAssetManager().DestroyUnregisteredTexture(Entry.Texture);
        }
    }
    Entries.Clear();
    TextureCount = 0;

    // The pictures that are read back are drawn again in the next run.
    for (const PWrite& Write : Writes)
    {
        FreeReadbackBuffers.Add(Write.Buffer);
    }
    Writes.Clear();
    for (const PBufferHandle Buffer : FreeReadbackBuffers)
    {
        Engine.GetDevice().DestroyBuffer(Buffer);
    }
    FreeReadbackBuffers.Clear();
    if (ResultBuffer.IsValid())
    {
        Engine.GetDevice().DestroyBuffer(ResultBuffer);
        ResultBuffer = {};
    }
    if (Target.IsValid())
    {
        Engine.GetDevice().DestroyTexture(Target);
        Target = {};
    }
    Renderer.Reset();
    Scene.Reset();
}

bool PRenderedThumbnails::CanRender(PName Type)
{
    return Type == PMeshData::TypeName || Type == PMaterialData::TypeName || Type == PModelData::TypeName;
}

void PRenderedThumbnails::Update(PEngine& Engine)
{
    ++Frame;
    Requested = {};
    FileReadCount = 0;
    if (bDrawn)
    {
        Finish(Engine);
    }
    UpdateWrites(Engine);
}

PThumbnail PRenderedThumbnails::Get(PEngine& Engine, const PGuid& Guid)
{
    PEntry& Entry = Entries.FindOrAdd(Guid);
    Entry.LastUsedFrame = Frame;
    const PSource Source = FindSource(Engine, Guid);
    if (Source != Entry.NewSource)
    {
        Entry.NewSource = Source;
        Entry.NewSourceFrame = Frame;
    }
    const bool bChanged = Source != Entry.Source && Entry.NewSourceFrame + SettleFrameCount <= Frame;
    const uint64 Revision = Engine.GetAssetRegistry().GetRevision();
    if (Entry.UsedAssetsCheckRevision != Revision)
    {
        Entry.UsedAssetsCheckRevision = Revision;
        Entry.bUsedAssetChanged |= HasNewRevision(Engine, Entry.UsedAssets);
    }
    const bool bIncomplete = Entry.bFailed || Entry.bMissingAssets;
    const bool bImportEnded = Entry.bStartedWhileImporting && !Engine.GetAssetWatcher().IsImporting();
    const bool bNewRevision = Entry.StartRevision != Revision;
    const bool bTryAgain = bIncomplete && (bNewRevision || bImportEnded);
    const bool bCheckEnded = Entry.bStartedBeforeCheck && Engine.GetAssetWatcher().HasCheckedOnce();
    const bool bNeedsPicture = !Entry.bStarted || bChanged || bTryAgain || bCheckEnded || Entry.bUsedAssetChanged;
    if (bNeedsPicture && !UseStoredPicture(Engine, Guid, Entry, Source) && !Requested.IsValid())
    {
        Requested = Guid;
    }
    return Entry.Texture.IsValid() ? PThumbnail{Entry.Texture, Size, Size} : PThumbnail();
}

void PRenderedThumbnails::Extract(PEngine& Engine)
{
    if (!Current.IsValid() && Requested.IsValid())
    {
        Current = Requested;
        Start(Engine);
    }
    if (!Current.IsValid())
    {
        if (bExtracted)
        {
            // Ends the use of the shaders. Not between two pictures, because the next one would have to wait for them.
            Renderer->Extract(*Scene);
            bExtracted = false;
        }
        UsedAssets.Clear();
        UnloadUnused(Engine);
        return;
    }

    // Also while it waits for the shaders, because its materials can change.
    LoadAssets(Engine);
    UnloadUnused(Engine);
    Renderer->Extract(*Scene);
    bExtracted = true;
    if (!Renderer->AreShadersReady() || !Engine.GetShaderLibrary().GetShader(OutputShader).HasBytecode())
    {
        return;
    }

    if (Target.IsValid())
    {
        return;
    }

    // Like the texture of the viewport: the pass writes linear values, and ImGui shows the stored ones.
    PTextureDesc Desc;
    Desc.Width = Size;
    Desc.Height = Size;
    Desc.Format = PPixelFormat::R8G8B8A8UnormSrgb;
    Desc.Usage = PTextureUsage::RenderTarget | PTextureUsage::ShaderResource;
    Desc.bReadStoredValues = true;
    Target = Engine.GetDevice().CreateTexture(Desc, "Rendered Thumbnail");
}

void PRenderedThumbnails::Upload(PCommandList& List)
{
    if (NewPicture.IsValid())
    {
        List.Transition(NewPicture, PTextureState::ShaderResource);
        NewPicture = {};
    }
    if (Target.IsValid())
    {
        Renderer->Upload(List);
    }
}

void PRenderedThumbnails::AddPasses(PRenderGraph& Graph)
{
    if (!Target.IsValid())
    {
        return;
    }
    static const PName ColorTexture = "EditorThumbnailColor";
    static const PName DepthTexture = "EditorThumbnailDepth";
    static const PName TargetTexture = "EditorThumbnail";
    PGraphTextureDesc ColorDesc;
    ColorDesc.Width = Size * Supersampling;
    ColorDesc.Height = Size * Supersampling;
    ColorDesc.Format = PPixelFormat::R16G16B16A16Float;
    ColorDesc.ClearColor = BackgroundColor;
    PGraphTextureDesc DepthDesc = ColorDesc;
    DepthDesc.Format = PPixelFormat::D32Float;
    Graph.CreateTexture(ColorTexture, ColorDesc);
    Graph.CreateTexture(DepthTexture, DepthDesc);
    Graph.ImportTexture(TargetTexture, Target);
    if (Renderer->NeedsSkinning())
    {
        Graph.AddComputePass("EditorThumbnailSkinning", Renderer->GetSkinningShader())
            .AlwaysRun()
            .Execute(
                [this](PRenderGraphContext& Context)
                {
                    Renderer->Skin(Context);
                });
    }
    Graph.AddRasterPass("EditorThumbnail")
        .Write(ColorTexture, PLoadAction::Clear)
        .Write(DepthTexture, PLoadAction::Clear)
        .Execute(
            [this](PRenderGraphContext& Context)
            {
                PFrameConstants Constants;
                Constants.AmbientColor = Renderer->GetAmbientColor();
                Constants.LightBuffer = Renderer->GetLightBufferIndex();
                Constants.LightCount = static_cast<uint32>(Renderer->GetLightCount());
                Constants.DirectionalLightCount = static_cast<uint32>(Renderer->GetDirectionalLightCount());
                Constants.DfgTable = Renderer->GetDfgTableIndex();
                Context.SetFrameConstants(Constants);
                Context.SetViewConstants(View);
                Renderer->DrawOpaque(Context, View.WorldToClip);
                Renderer->DrawTranslucent(Context, View.WorldToClip, View.CameraPosition);
            });
    Graph.AddFullscreenPass("EditorThumbnailOutput", OutputShader)
        .Read(ColorTexture)
        .Write(TargetTexture)
        .Execute(
            [this](PRenderGraphContext& Context)
            {
                POutputConstants Constants;
                Constants.SourceIndex = Context.GetIndex(ColorTexture);
                Context.GetCommandList().SetDrawConstants(Constants);

                // Until then, it can have the default material.
                bDrawn = PipelineCache->GetCreatingCount() == 0;
            });
    if (!bStoresCurrent)
    {
        return;
    }
    Graph.AddComputePass("EditorThumbnailRead", ReadShader)
        .Read(TargetTexture)
        .AlwaysRun()
        .Execute(
            [this](PRenderGraphContext& Context)
            {
                if (!bDrawn || bMissingAssets || FreeReadbackBuffers.IsEmpty())
                {
                    return;
                }
                PReadConstants Constants;
                Constants.SourceIndex = Context.GetIndex(TargetTexture);
                Constants.ResultIndex = Device->GetBuffer(ResultBuffer).GetUnorderedAccessIndex();
                Constants.Size = Size;
                PCommandList& List = Context.GetCommandList();
                List.SetDrawConstants(Constants);
                List.Dispatch(Size / 8, Size / 8);
                PWrite& Write = Writes.Emplace();
                Write.Guid = Current;
                Write.Assets = CurrentAssets;
                Write.Buffer = FreeReadbackBuffers.Pop();
                Write.FramesLeft = PDevice::FrameCount + 1;
                List.CopyBuffer(Write.Buffer, 0, ResultBuffer, 0, PixelByteCount);
                bWriteQueued = true;
            });
}

PRenderedThumbnails::PSource PRenderedThumbnails::FindSource(PEngine& Engine, const PGuid& Guid)
{
    PSource Source;
    if (const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Guid))
    {
        Source.ImportRevision = Info->Revision;
    }
    const PMaterialAssetHandle Material = Engine.GetAssetManager().FindMaterial(Guid);
    if (Material.IsValid())
    {
        Source.ChangeCount = Engine.GetAssetManager().GetMaterial(Material).ChangeCount;
    }
    return Source;
}

void PRenderedThumbnails::Start(PEngine& Engine)
{
    PEntry& Entry = *Entries.Find(Current);
    Entry.bStarted = true;
    Entry.Source = FindSource(Engine, Current);
    Entry.StartRevision = Engine.GetAssetRegistry().GetRevision();
    Entry.bStartedWhileImporting = Engine.GetAssetWatcher().IsImporting();
    Entry.bStartedBeforeCheck = !Engine.GetAssetWatcher().HasCheckedOnce();
    Entry.bUsedAssetChanged = false;
    Entry.bFailed = !Place(Engine);
    if (Entry.bFailed)
    {
        Clear();
        return;
    }
    bWriteQueued = false;

    // Before the first check, the next one can import the assets again.
    bStoresCurrent = Engine.GetAssetWatcher().HasCheckedOnce() && FindPictureAssets(Engine, CurrentAssets);
    PlaceView(Engine);
}

bool PRenderedThumbnails::Place(PEngine& Engine)
{
    PAssetManager& AssetManager = Engine.GetAssetManager();
    const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Current);
    if (!Info)
    {
        return false;
    }
    if (Info->Type == PModelData::TypeName)
    {
        const PAssetRegistry& Registry = Engine.GetAssetRegistry();
        PAssetImportManager& ImportManager = Engine.GetAssetImportManager();
        const PResult<PEntityHandle> Spawned = PModelSpawner::Spawn(*Scene, Registry, ImportManager, Current);
        if (!Spawned.IsOk())
        {
            // The cache can be missing while the sources are imported.
            if (!Engine.GetAssetWatcher().IsImporting())
            {
                PE_LOG(LogEditor, Error, "{}", Spawned.GetError());
            }
            return false;
        }
        Root = Spawned.GetValue();
    }
    else if (Info->Type == PMaterialData::TypeName)
    {
        if (!AssetManager.LoadMaterial(Current).IsValid())
        {
            return false;
        }
        PMeshComponent Mesh;
        Mesh.Mesh = PEngineAssets::SphereMesh;
        Mesh.Materials.Add({PEngineAssets::SphereSlot, Current});
        Root = Scene->CreateEntity(Info->Name);
        Scene->AddComponent(Root, Mesh);
    }
    else
    {
        PlaceMesh(Engine, *Info);
    }

    LoadAssets(Engine);
    bool bLoaded = false;
    Scene->ForEachComponent<PMeshComponent>(
        [&AssetManager, &bLoaded](PEntityHandle, const PMeshComponent& Mesh)
        {
            bLoaded |= AssetManager.FindMesh(Mesh.Mesh).IsValid();
        });
    return bLoaded;
}

void PRenderedThumbnails::PlaceMesh(PEngine& Engine, const PAssetInfo& Info)
{
    const PMeshNode Node = FindNode(Engine, Info);
    Root = Scene->CreateEntity(Info.Name);
    PEntityHandle Entity = Root;
    for (const PTransform& Transform : Node.Transforms)
    {
        Entity = Scene->CreateEntity(Info.Name, Entity);
        Scene->SetTransform(Entity, Transform);
    }
    Scene->AddComponent<PMeshComponent>(Entity).Mesh = Current;

    // The bounds and the size are the ones of the reference pose.
    LoadAssets(Engine);
    const PAssetManager& AssetManager = Engine.GetAssetManager();
    const PMeshAssetHandle Mesh = AssetManager.FindMesh(Current);
    const int32 BoneCount = Mesh.IsValid() ? AssetManager.GetMesh(Mesh).BoneCount : 0;
    if (BoneCount > 0)
    {
        const PGuid Skeleton = Node.Skeleton.IsValid() ? Node.Skeleton : FindSkeletonWithBones(Engine, BoneCount);
        if (Skeleton.IsValid())
        {
            Scene->AddComponent<PSkeletonComponent>(Entity, {Skeleton, {}});
        }
    }
}

PRenderedThumbnails::PMeshNode PRenderedThumbnails::FindNode(PEngine& Engine, const PAssetInfo& Mesh)
{
    const PAssetRegistry& Registry = Engine.GetAssetRegistry();
    for (const PAssetInfo& Info : Registry.GetAssets(PModelData::TypeName))
    {
        if (Mesh.SourcePath.IsEmpty() || !(Info.SourcePath == Mesh.SourcePath))
        {
            continue;
        }
        const PResult<PArray<uint8>> Bytes = Engine.GetAssetImportManager().ReadCache(Info);
        if (!Bytes.IsOk())
        {
            continue;
        }
        const PResult<PModelData> Model = PModelData::Deserialize(Bytes.GetValue());
        if (!Model.IsOk())
        {
            continue;
        }
        const PArray<PModelNode>& Nodes = Model.GetValue().Nodes;
        for (const PModelNode& Node : Nodes)
        {
            if (!(Node.Mesh == Mesh.Name))
            {
                continue;
            }
            PMeshNode Found;
            for (const PModelNode* Parent = &Node; Parent;
                 Parent = Parent->Parent >= 0 ? &Nodes[Parent->Parent] : nullptr)
            {
                PTransform Transform = Parent->Transform;
                Transform.Translation = {};
                Found.Transforms.Insert(0, Transform);
            }
            const PAssetInfo* Skeleton = Registry.FindByPath(
                PAssetRegistry::MakeVirtualPath(Info.SourcePath, PSkeletonData::TypeName, Node.Skeleton));
            Found.Skeleton = Skeleton ? Skeleton->Guid : PGuid();
            return Found;
        }
    }
    return {};
}

PGuid PRenderedThumbnails::FindSkeletonWithBones(PEngine& Engine, int32 BoneCount) const
{
    PAssetManager& AssetManager = Engine.GetAssetManager();
    const PString SourcePath = Engine.GetAssetRegistry().Find(Current)->SourcePath;
    for (const PAssetInfo& Info : Engine.GetAssetRegistry().GetAssets(PSkeletonData::TypeName))
    {
        if (!(Info.SourcePath == SourcePath))
        {
            continue;
        }
        const PSkeletonAssetHandle Skeleton = AssetManager.LoadSkeleton(Info.Guid);
        if (Skeleton.IsValid() && AssetManager.GetSkeleton(Skeleton).Data.Bones.Num() >= BoneCount)
        {
            return Info.Guid;
        }
    }
    return {};
}

void PRenderedThumbnails::LoadAssets(PEngine& Engine)
{
    PAssetManager& AssetManager = Engine.GetAssetManager();
    UsedAssets.Clear();
    PictureAssets.Clear();
    bMissingAssets = false;
    PArray<PGuid> Materials;
    Scene->ForEachComponent<PSkeletonComponent>(
        [this](PEntityHandle, const PSkeletonComponent& Component)
        {
            PictureAssets.Add(Component.Skeleton);
        });
    Scene->ForEachComponent<PMeshComponent>(
        [this, &AssetManager, &Materials](PEntityHandle, const PMeshComponent& Component)
        {
            PictureAssets.Add(Component.Mesh);
            const bool bWasLoaded = AssetManager.FindMesh(Component.Mesh).IsValid();
            const PMeshAssetHandle Mesh = AssetManager.LoadMesh(Component.Mesh);
            if (!Mesh.IsValid())
            {
                bMissingAssets = true;
                return;
            }
            UsedAssets.Add(Component.Mesh);
            if (!bWasLoaded)
            {
                LoadedAssets.Add(Component.Mesh);
            }
            for (const PMeshSection& Section : AssetManager.GetMesh(Mesh).Sections)
            {
                Materials.Add(Section.Material.Guid);
            }
            for (const PMaterialOverride& Override : Component.Materials)
            {
                Materials.Add(Override.Material);
            }
        });
    for (const PGuid& Guid : Materials)
    {
        const PMaterialAssetHandle Material = Guid.IsValid() ? AssetManager.LoadMaterial(Guid) : PMaterialAssetHandle();
        if (!Material.IsValid())
        {
            bMissingAssets |= Guid.IsValid();
            continue;
        }
        PictureAssets.Add(Guid);
        for (const PMaterialValue& Value : AssetManager.GetMaterial(Material).Values)
        {
            const PGuid& Texture = Value.Texture.Guid;
            if (!Texture.IsValid())
            {
                continue;
            }
            UsedAssets.Add(Texture);
            PictureAssets.Add(Texture);
            if (AssetManager.FindTexture(Texture).IsValid())
            {
                continue;
            }
            if (AssetManager.LoadTexture(Texture).IsValid())
            {
                LoadedAssets.Add(Texture);
            }
            else
            {
                bMissingAssets = true;
            }
        }
    }
}

void PRenderedThumbnails::PlaceView(PEngine& Engine)
{
    const PAssetManager& AssetManager = Engine.GetAssetManager();
    PArray<PVector3> Corners;
    std::as_const(*Scene).ForEachComponent<PMeshComponent>(
        [this, &AssetManager, &Corners](PEntityHandle Entity, const PMeshComponent& Component)
        {
            const PMeshAssetHandle Handle = AssetManager.FindMesh(Component.Mesh);
            if (!Handle.IsValid())
            {
                return;
            }
            const PMeshAsset& Mesh = AssetManager.GetMesh(Handle);
            const PMatrix LocalToWorld = Scene->GetWorldMatrix(Entity);
            for (const float X : {Mesh.BoundsMin.X, Mesh.BoundsMax.X})
            {
                for (const float Y : {Mesh.BoundsMin.Y, Mesh.BoundsMax.Y})
                {
                    for (const float Z : {Mesh.BoundsMin.Z, Mesh.BoundsMax.Z})
                    {
                        Corners.Add(LocalToWorld.TransformPosition({X, Y, Z}));
                    }
                }
            }
        });

    PVector3 Min = Corners[0];
    PVector3 Max = Corners[0];
    for (const PVector3& Corner : Corners)
    {
        Min = {PMath::Min(Min.X, Corner.X), PMath::Min(Min.Y, Corner.Y), PMath::Min(Min.Z, Corner.Z)};
        Max = {PMath::Max(Max.X, Corner.X), PMath::Max(Max.Y, Corner.Y), PMath::Max(Max.Z, Corner.Z)};
    }
    const PVector3 Center = (Min + Max) * 0.5f;
    const PQuaternion Rotation = MakeRotation(ViewYawDegrees, ViewPitchDegrees);
    constexpr float HalfFov = ViewFovDegrees * 0.5f * (PMath::Pi / 180.0f);
    float Distance = 0.0f;
    float Radius = 0.0f;
    if (Engine.GetAssetRegistry().Find(Current)->Type == PMaterialData::TypeName)
    {
        // The box of a ball is much larger than the ball.
        Radius = Max.X - Center.X;
        Distance = Radius / PMath::Sin(HalfFov);
    }
    else
    {
        for (const PVector3& Corner : Corners)
        {
            const PVector3 Offset = Corner - Center;
            const float Side = PMath::Max(
                PMath::Abs(PVector3::Dot(Offset, Rotation.GetRight())),
                PMath::Abs(PVector3::Dot(Offset, Rotation.GetUp())));
            const float Depth = PVector3::Dot(Offset, Rotation.GetForward());
            Distance = PMath::Max(Distance, Side / PMath::Tan(HalfFov) - Depth);
            Radius = PMath::Max(Radius, PMath::Sqrt(PVector3::Dot(Offset, Offset)));
        }
    }

    // In cm. Everything can be in one point.
    constexpr float MinNearPlane = 0.01f;
    Distance = PMath::Max(Distance * ViewDistanceScale, MinNearPlane);
    const float NearPlane = PMath::Max((Distance - Radius) * 0.5f, MinNearPlane);
    PTransform ViewToWorld;
    ViewToWorld.Translation = Center - Rotation.GetForward() * Distance;
    ViewToWorld.Rotation = Rotation;
    constexpr float ViewSize = static_cast<float>(Size * Supersampling);
    View = PViewConstants::Make(
        ViewToWorld.ToMatrix(),
        PMatrix::MakePerspective(HalfFov * 2.0f, 1.0f, NearPlane),
        {ViewSize, ViewSize},
        NearPlane,
        PCameraComponent().GetExposure());
}

void PRenderedThumbnails::Finish(PEngine& Engine)
{
    PEntry& Entry = *Entries.Find(Current);
    SetTexture(Engine, Entry, std::exchange(Target, {}));
    Entry.bMissingAssets = bMissingAssets;
    Entry.UsedAssets.Clear();
    for (const PGuid& Guid : PictureAssets)
    {
        AddUsedAsset(Engine, Entry, Guid);
    }
    Entry.Assets.Clear();
    if (std::exchange(bWriteQueued, false))
    {
        // The assets can have changed while it was drawn.
        if (FindSource(Engine, Current) == Entry.Source)
        {
            Entry.Assets = CurrentAssets;
        }
        else
        {
            Writes.Last().bCancelled = true;
        }
    }
    bDrawn = false;
    NewPicture = Entry.Texture;
    Clear();
}

void PRenderedThumbnails::AddUsedAsset(PEngine& Engine, PEntry& Entry, const PGuid& Guid)
{
    const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Guid);
    Entry.UsedAssets.Add({Guid, Info ? Info->Revision : 0});
}

bool PRenderedThumbnails::HasNewRevision(PEngine& Engine, const PArray<PUsedAsset>& Assets)
{
    for (const PUsedAsset& Asset : Assets)
    {
        const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Asset.Guid);
        if ((Info ? Info->Revision : 0) != Asset.Revision)
        {
            return true;
        }
    }
    return false;
}

bool PRenderedThumbnails::UseStoredPicture(PEngine& Engine, const PGuid& Guid, PEntry& Entry, const PSource& Source)
{
    const uint64 Revision = Engine.GetAssetRegistry().GetRevision();
    if (Entry.Assets.IsEmpty() || !HasSameKeys(Engine, Entry.Assets))
    {
        if (!Engine.GetAssetWatcher().HasCheckedOnce())
        {
            // Until then, the keys can be old. Waits instead of drawing what the file may have.
            if (!std::exchange(Entry.bLookedForFile, true))
            {
                Entry.bHasFile = PFileSystem::Exists(GetFile(Guid));
            }
            return Entry.bHasFile;
        }
        if (Entry.bFileOld && Entry.FileRevision == Revision)
        {
            return false;
        }
        if (FileReadCount >= MaxFileReadCount)
        {
            // Reads it in a later frame.
            return true;
        }
        ++FileReadCount;
        if (!ReadFile(Engine, Guid, Entry))
        {
            Entry.bFileOld = true;
            Entry.FileRevision = Revision;
            return false;
        }
    }
    Entry.bStarted = true;
    Entry.Source = Source;
    Entry.bFailed = false;
    Entry.bMissingAssets = false;
    Entry.StartRevision = Revision;
    Entry.bStartedWhileImporting = false;
    Entry.bStartedBeforeCheck = false;
    Entry.bUsedAssetChanged = false;
    Entry.bFileOld = false;
    return true;
}

bool PRenderedThumbnails::ReadFile(PEngine& Engine, const PGuid& Guid, PEntry& Entry)
{
    const PPath File = GetFile(Guid);
    const PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(File);
    if (!Bytes.IsOk())
    {
        return false;
    }
    PBinaryReader Reader(Bytes.GetValue().GetData(), Bytes.GetValue().Num());
    uint32 Magic = 0;
    uint32 Version = 0;
    PArray<PPictureAsset> Assets;
    PTextureData Data;
    const bool bRead = Reader.ReadValue(Magic) && Reader.ReadValue(Version) && Reader.ReadArray(Assets) &&
                       Reader.ReadArray(Data.Bytes);
    if (!bRead || Magic != FileMagic || Version != FileVersion || Data.Bytes.Num() != PixelByteCount)
    {
        // Damaged, or of another version.
        PFileSystem::Remove(File);
        return false;
    }
    if (!HasSameKeys(Engine, Assets))
    {
        return false;
    }

    // The stored values, like the texture that was drawn.
    Data.Width = Size;
    Data.Height = Size;
    Data.Format = PPixelFormat::R8G8B8A8Unorm;
    Data.Mips.Add({Size, Size, Size * 4, 0, PixelByteCount});
    const PTextureHandle Texture = Engine.GetAssetManager().CreateUnregisteredTexture("Thumbnail", std::move(Data));
    SetTexture(Engine, Entry, Texture);
    Entry.UsedAssets.Clear();
    for (const PPictureAsset& Asset : Assets)
    {
        AddUsedAsset(Engine, Entry, Asset.Guid);
    }
    Entry.Assets = std::move(Assets);
    return true;
}

bool PRenderedThumbnails::HasSameKeys(PEngine& Engine, const PArray<PPictureAsset>& Assets)
{
    for (const PPictureAsset& Asset : Assets)
    {
        uint64 Key = 0;
        if (!FindKey(Engine, Asset.Guid, Key) || Key != Asset.Key)
        {
            return false;
        }
    }
    return !Assets.IsEmpty();
}

bool PRenderedThumbnails::FindKey(PEngine& Engine, const PGuid& Guid, uint64& OutKey)
{
    const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Guid);
    if (!Info)
    {
        return false;
    }
    const PAssetManager& AssetManager = Engine.GetAssetManager();
    const PMaterialAssetHandle Material = AssetManager.FindMaterial(Guid);
    if (Material.IsValid())
    {
        const PMaterialAsset& Asset = AssetManager.GetMaterial(Material);
        if (Asset.ChangeCount != Asset.SavedChangeCount)
        {
            return false;
        }
    }
    if (IsEngineAsset(Guid))
    {
        OutKey = 0;
        return true;
    }
    OutKey = Engine.GetAssetImportManager().FindImportKey(*Info);
    return OutKey != 0;
}

bool PRenderedThumbnails::FindPictureAssets(PEngine& Engine, PArray<PPictureAsset>& OutAssets) const
{
    OutAssets.Clear();
    PArray<PGuid> Guids = {Current};
    for (const PGuid& Guid : PictureAssets)
    {
        if (!Guids.Contains(Guid))
        {
            Guids.Add(Guid);
        }
    }
    for (const PGuid& Guid : Guids)
    {
        uint64 Key = 0;
        if (!FindKey(Engine, Guid, Key))
        {
            return false;
        }
        OutAssets.Add({Guid, Key});
    }
    return true;
}

PPath PRenderedThumbnails::GetFile(const PGuid& Guid) const
{
    return Directory / PPath(Guid.ToString() + ".pthumbnail");
}

void PRenderedThumbnails::SetTexture(PEngine& Engine, PEntry& Entry, PTextureHandle Texture)
{
    if (Entry.Texture.IsValid())
    {
        Engine.GetAssetManager().DestroyUnregisteredTexture(Entry.Texture);
        --TextureCount;
    }
    else
    {
        while (TextureCount >= MaxCount && RemoveOldest(Engine))
        {
        }
    }
    Entry.Texture = Texture;
    ++TextureCount;
}

void PRenderedThumbnails::UpdateWrites(PEngine& Engine)
{
    for (int32 Index = Writes.Num() - 1; Index >= 0; --Index)
    {
        PWrite& Write = Writes[Index];
        if (--Write.FramesLeft > 0)
        {
            continue;
        }
        if (!Write.bCancelled)
        {
            PBinaryWriter Writer;
            Writer.WriteValue(FileMagic);
            Writer.WriteValue(FileVersion);
            Writer.WriteArray(Write.Assets);
            Writer.WriteValue(static_cast<uint32>(PixelByteCount));
            Writer.Write(Engine.GetDevice().GetBuffer(Write.Buffer).GetMappedData(), PixelByteCount);
            JobQueue->Add(
                [File = GetFile(Write.Guid), Bytes = std::move(Writer.Bytes)]()
                {
                    const uint64 ByteCount = static_cast<uint64>(Bytes.Num());
                    const PResult<void> Written = PFileSystem::WriteBytesAtomic(File, Bytes.GetData(), ByteCount);
                    if (!Written.IsOk())
                    {
                        PE_LOG(LogEditor, Warning, "Failed to keep a thumbnail: {}", Written.GetError());
                    }
                });
        }
        FreeReadbackBuffers.Add(Write.Buffer);
        Writes.RemoveAt(Index);
    }
}

void PRenderedThumbnails::Clear()
{
    if (Root.IsValid())
    {
        Scene->DestroyEntity(Root);
        Root = {};
    }
    Current = {};
}

void PRenderedThumbnails::UnloadUnused(PEngine& Engine)
{
    PArray<PGuid> Kept;
    for (const PGuid& Guid : LoadedAssets)
    {
        if (UsedAssets.Contains(Guid))
        {
            Kept.Add(Guid);
        }
        else if (!Engine.GetRenderer().UsesMesh(Guid) && !Engine.GetRenderer().UsesTexture(Guid))
        {
            // Only one of them knows the asset.
            Engine.GetAssetManager().UnloadMesh(Guid);
            Engine.GetAssetManager().UnloadTexture(Guid);
        }
    }
    LoadedAssets = std::move(Kept);
}

bool PRenderedThumbnails::RemoveOldest(PEngine& Engine)
{
    PGuid Oldest;

    // The ones of the last frame are probably still shown.
    uint64 OldestFrame = Frame - 1;
    for (const auto& [Guid, Entry] : Entries)
    {
        if (Entry.Texture.IsValid() && Entry.LastUsedFrame < OldestFrame)
        {
            Oldest = Guid;
            OldestFrame = Entry.LastUsedFrame;
        }
    }
    if (!Oldest.IsValid())
    {
        return false;
    }
    Engine.GetAssetManager().DestroyUnregisteredTexture(Entries.Find(Oldest)->Texture);
    Entries.Remove(Oldest);
    --TextureCount;
    return true;
}
