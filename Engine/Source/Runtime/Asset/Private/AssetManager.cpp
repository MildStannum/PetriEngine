#include "Asset/AssetManager.h"

#include "Asset/AssetImportManager.h"
#include "Asset/AssetLog.h"
#include "Asset/AssetRegistry.h"
#include "Core/Assert.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Path.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

#include <utility>

namespace
{
constexpr const char* EmptyMeshError = "The mesh has no triangles";

// Removes the data of the asset that has not been uploaded yet.
template <typename PendingType, typename HandleType>
void RemovePending(PArray<PendingType>& Items, HandleType Handle)
{
    for (int32 Index = Items.Num() - 1; Index >= 0; --Index)
    {
        if (Items[Index].Handle == Handle)
        {
            Items.RemoveAt(Index);
        }
    }
}

PSkeletonAsset MakeSkeleton(const PGuid& Guid, PSkeletonData Data)
{
    PSkeletonAsset Asset;
    Asset.Guid = Guid;
    Asset.Data = std::move(Data);
    PArray<PTransform> Locals;
    Asset.Data.GetReferencePose(Locals);
    Asset.Data.MakeSkinMatrices(Locals, Asset.ReferenceSkinMatrices);
    return Asset;
}
}

PAssetManager::PAssetManager(PDevice& InDevice, PAssetRegistry& InRegistry, const PAssetImportManager& InImportManager)
    : Device(InDevice),
      Registry(InRegistry),
      ImportManager(InImportManager)
{
}

PAssetManager::~PAssetManager()
{
    Textures.ForEach(
        [this](const PTextureAsset& Asset)
        {
            Device.DestroyTexture(Asset.Texture);
        });
    Meshes.ForEach(
        [this](const PMeshAsset& Asset)
        {
            DestroyBuffers(Asset);
        });
}

PTextureAssetHandle PAssetManager::LoadTexture(const PGuid& Guid)
{
    PE_ASSERT(!Device.IsInFrame());
    const PTextureAssetHandle Loaded = FindTexture(Guid);
    if (Loaded.IsValid())
    {
        return Loaded;
    }

    if (HasFailed(FailedTextures, Guid))
    {
        return {};
    }

    const PAssetInfo* Info = FindInfo(Guid, PTextureData::TypeName);
    if (!Info)
    {
        FailedTextures.Add(Guid, Registry.Find(Guid) != nullptr);
        return {};
    }
    PResult<PTextureData> Data = ReadTexture(*Info);
    if (!Data.IsOk())
    {
        LogFailedLoad(PString::Format("Failed to load {}: {}", Info->VirtualPath, Data.GetError()));
        FailedTextures.Add(Guid, true);
        return {};
    }
    FailedTextures.Remove(Guid);
    return AddTexture(Guid, Info->VirtualPath, std::move(Data.GetValue()));
}

PTextureHandle PAssetManager::CreateUnregisteredTexture(PStringView Name, PTextureData Data, bool bIgnoreAlpha)
{
    const PTextureHandle Texture = CreateGpuTexture(Name, Data, bIgnoreAlpha);
    PendingTextures.Add({Texture, std::move(Data)});
    return Texture;
}

void PAssetManager::DestroyUnregisteredTexture(PTextureHandle Texture)
{
    RemovePending(PendingTextures, Texture);
    Device.DestroyTexture(Texture);
}

PTextureAssetHandle PAssetManager::CreateTexture(const PAssetInfo& Info, const PTextureData& Data)
{
    PE_ASSERT(!Device.IsInFrame());
    PE_ASSERT(Info.Type == PTextureData::TypeName);
    if (!Registry.Register(Info))
    {
        return {};
    }
    return AddTexture(Info.Guid, Info.VirtualPath, Data);
}

PMeshAssetHandle PAssetManager::LoadMesh(const PGuid& Guid)
{
    PE_ASSERT(!Device.IsInFrame());
    const PMeshAssetHandle Loaded = FindMesh(Guid);
    if (Loaded.IsValid())
    {
        return Loaded;
    }

    if (HasFailed(FailedMeshes, Guid))
    {
        return {};
    }

    const PAssetInfo* Info = FindInfo(Guid, PMeshData::TypeName);
    if (!Info)
    {
        FailedMeshes.Add(Guid, Registry.Find(Guid) != nullptr);
        return {};
    }
    PResult<PMeshData> Data = ReadMesh(*Info);
    if (!Data.IsOk())
    {
        LogFailedLoad(PString::Format("Failed to load {}: {}", Info->VirtualPath, Data.GetError()));
        FailedMeshes.Add(Guid, true);
        return {};
    }
    FailedMeshes.Remove(Guid);
    return AddMesh(Guid, Info->VirtualPath, std::move(Data.GetValue()));
}

PMeshAssetHandle PAssetManager::CreateMesh(const PAssetInfo& Info, const PMeshData& Data)
{
    PE_ASSERT(!Device.IsInFrame());
    PE_ASSERT(Info.Type == PMeshData::TypeName);
    if (Data.Positions.IsEmpty() || Data.Indices.IsEmpty())
    {
        PE_LOG(LogAsset, Error, "Failed to create {}: {}", Info.VirtualPath, EmptyMeshError);
        return {};
    }
    if (!Registry.Register(Info))
    {
        return {};
    }
    return AddMesh(Info.Guid, Info.VirtualPath, Data);
}

bool PAssetManager::UnloadTexture(const PGuid& Guid)
{
    PE_ASSERT(!Device.IsInFrame());
    const PTextureAssetHandle Handle = FindTexture(Guid);
    if (!Handle.IsValid() || IsMadeByCode(Guid))
    {
        return false;
    }
    const PTextureHandle Texture = Textures.Get(Handle).Texture;
    RemovePending(PendingTextures, Texture);
    Device.DestroyTexture(Texture);

    // Guid can be the one in the asset.
    GuidToTexture.Remove(Guid);
    Textures.Remove(Handle);
    ++OwnTextureRevision;
    return true;
}

bool PAssetManager::UnloadMesh(const PGuid& Guid)
{
    PE_ASSERT(!Device.IsInFrame());
    const PMeshAssetHandle Handle = FindMesh(Guid);
    if (!Handle.IsValid() || IsMadeByCode(Guid))
    {
        return false;
    }
    RemovePending(PendingMeshes, Handle);
    DestroyBuffers(Meshes.Get(Handle));
    GuidToMesh.Remove(Guid);
    Meshes.Remove(Handle);
    ++OwnRevision;
    return true;
}

PMaterialAssetHandle PAssetManager::LoadMaterial(const PGuid& Guid)
{
    PE_ASSERT(!Device.IsInFrame());
    const PMaterialAssetHandle Loaded = FindMaterial(Guid);
    if (Loaded.IsValid())
    {
        return Loaded;
    }

    if (HasFailed(FailedMaterials, Guid))
    {
        return {};
    }

    const PAssetInfo* Info = FindInfo(Guid, PMaterialData::TypeName);
    if (!Info)
    {
        FailedMaterials.Add(Guid, Registry.Find(Guid) != nullptr);
        return {};
    }
    PResult<PMaterialData> Data = ReadMaterial(*Info);
    if (!Data.IsOk())
    {
        LogFailedLoad(PString::Format("Failed to load {}: {}", Info->VirtualPath, Data.GetError()));
        FailedMaterials.Add(Guid, true);
        return {};
    }
    FailedMaterials.Remove(Guid);
    ResolveTextures(Data.GetValue(), *Info);
    return AddMaterial(Guid, std::move(Data.GetValue()));
}

PMaterialAssetHandle PAssetManager::CreateMaterial(const PAssetInfo& Info, const PMaterialData& Data)
{
    PE_ASSERT(!Device.IsInFrame());
    PE_ASSERT(Info.Type == PMaterialData::TypeName);
    if (!Registry.Register(Info))
    {
        return {};
    }
    return AddMaterial(Info.Guid, Data);
}

PAnimationAssetHandle PAssetManager::LoadAnimation(const PGuid& Guid)
{
    PE_ASSERT(!Device.IsInFrame());
    const PAnimationAssetHandle Loaded = FindAnimation(Guid);
    if (Loaded.IsValid())
    {
        return Loaded;
    }

    if (HasFailed(FailedAnimations, Guid))
    {
        return {};
    }

    const PAssetInfo* Info = FindInfo(Guid, PAnimationData::TypeName);
    if (!Info)
    {
        FailedAnimations.Add(Guid, Registry.Find(Guid) != nullptr);
        return {};
    }
    PResult<PAnimationData> Data = ReadAnimation(*Info);
    if (!Data.IsOk())
    {
        LogFailedLoad(PString::Format("Failed to load {}: {}", Info->VirtualPath, Data.GetError()));
        FailedAnimations.Add(Guid, true);
        return {};
    }
    FailedAnimations.Remove(Guid);
    const PAnimationAssetHandle Handle = Animations.Add({Guid, std::move(Data.GetValue())});
    GuidToAnimation.Add(Guid, Handle);
    return Handle;
}

PSkeletonAssetHandle PAssetManager::LoadSkeleton(const PGuid& Guid)
{
    PE_ASSERT(!Device.IsInFrame());
    const PSkeletonAssetHandle Loaded = FindSkeleton(Guid);
    if (Loaded.IsValid())
    {
        return Loaded;
    }

    if (HasFailed(FailedSkeletons, Guid))
    {
        return {};
    }

    const PAssetInfo* Info = FindInfo(Guid, PSkeletonData::TypeName);
    if (!Info)
    {
        FailedSkeletons.Add(Guid, Registry.Find(Guid) != nullptr);
        return {};
    }
    PResult<PSkeletonData> Data = ReadSkeleton(*Info);
    if (!Data.IsOk())
    {
        LogFailedLoad(PString::Format("Failed to load {}: {}", Info->VirtualPath, Data.GetError()));
        FailedSkeletons.Add(Guid, true);
        return {};
    }
    FailedSkeletons.Remove(Guid);
    const PSkeletonAssetHandle Handle = Skeletons.Add(MakeSkeleton(Guid, std::move(Data.GetValue())));
    GuidToSkeleton.Add(Guid, Handle);
    return Handle;
}

void PAssetManager::SetMaterialValue(
    PMaterialAssetHandle Handle, PStringView Name, const double* Components, int32 Count)
{
    PE_ASSERT(!Device.IsInFrame());
    PE_ASSERT(Count > 0);
    PMaterialValue Value;
    Value.Name = PString(Name);
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Value.Components.Add(Components[Index]);
    }
    SetMaterialValue(Handle, std::move(Value));
}

void PAssetManager::SetMaterialTexture(PMaterialAssetHandle Handle, PStringView Name, const PGuid& Texture)
{
    PE_ASSERT(!Device.IsInFrame());
    PE_ASSERT(Texture.IsValid());
    PMaterialValue Value;
    Value.Name = PString(Name);
    Value.Texture = Registry.MakeReference(Texture);
    SetMaterialValue(Handle, std::move(Value));
}

void PAssetManager::RemoveMaterialValue(PMaterialAssetHandle Handle, PStringView Name)
{
    PE_ASSERT(!Device.IsInFrame());
    PMaterialAsset& Asset = Materials.Get(Handle);
    for (int32 Index = 0; Index < Asset.Values.Num(); ++Index)
    {
        if (Asset.Values[Index].Name == Name)
        {
            Asset.Values.RemoveAt(Index);
            ++Asset.ChangeCount;
            return;
        }
    }
}

void PAssetManager::SetMaterialShadingModel(PMaterialAssetHandle Handle, PStringView Name)
{
    PE_ASSERT(!Device.IsInFrame());
    PMaterialAsset& Asset = Materials.Get(Handle);
    Asset.ShadingModel = PString(Name);
    ++Asset.Revision;
    ++Asset.ChangeCount;
}

void PAssetManager::SetMaterialBlendMode(PMaterialAssetHandle Handle, PBlendMode BlendMode)
{
    PE_ASSERT(!Device.IsInFrame());
    PMaterialAsset& Asset = Materials.Get(Handle);
    Asset.BlendMode = BlendMode;
    ++Asset.ChangeCount;
    ++OwnRevision;
}

void PAssetManager::SetMaterialAlphaCutoff(PMaterialAssetHandle Handle, float AlphaCutoff)
{
    PE_ASSERT(!Device.IsInFrame());
    PMaterialAsset& Asset = Materials.Get(Handle);
    Asset.AlphaCutoff = AlphaCutoff;
    ++Asset.ChangeCount;
}

void PAssetManager::SetMaterialTwoSided(PMaterialAssetHandle Handle, bool bTwoSided)
{
    PE_ASSERT(!Device.IsInFrame());
    PMaterialAsset& Asset = Materials.Get(Handle);
    Asset.bTwoSided = bTwoSided;
    ++Asset.ChangeCount;
}

PResult<void> PAssetManager::SaveMaterial(PMaterialAssetHandle Handle)
{
    PMaterialAsset& Asset = Materials.Get(Handle);
    const PAssetInfo* Info = Registry.Find(Asset.Guid);
    if (!Info || Info->SourcePath.IsEmpty())
    {
        return PError{PString::Format("The material {} has no file", Asset.Guid.ToString())};
    }
    const PResult<PPath> File = PPaths::ToRealPath(Info->SourcePath);
    if (!File.IsOk())
    {
        return PError{File.GetError()};
    }

    PMaterialData Data = {
        Asset.Surface, Asset.Values, Asset.ShadingModel, Asset.BlendMode, Asset.AlphaCutoff, Asset.bTwoSided};
    for (PMaterialValue& Value : Data.Values)
    {
        // The texture may have another path since the material was loaded.
        if (Registry.Find(Value.Texture.Guid))
        {
            Value.Texture = Registry.MakeReference(Value.Texture.Guid);
        }
    }
    PString Text = PJson::Write(Data.ToJson());
    const PResult<void> Written = PFileSystem::WriteBytesAtomic(
        File.GetValue(), Text.CStr(), static_cast<uint64>(Text.Length()));
    if (Written.IsOk())
    {
        Asset.SavedText = std::move(Text);
        Asset.SavedChangeCount = Asset.ChangeCount;
    }
    return Written;
}

void PAssetManager::RevertMaterial(PMaterialAssetHandle Handle)
{
    PMaterialAsset& Asset = Materials.Get(Handle);

    // It is still there if the saved file was the same as before, because then nothing was imported.
    Asset.SavedText = PString();
    Reload({Asset.Guid});
}

void PAssetManager::Reload(const PArray<PGuid>& Assets)
{
    PE_ASSERT(!Device.IsInFrame());
    ++OwnRevision;
    ++OwnTextureRevision;
    for (const PGuid& Guid : Assets)
    {
        FailedTextures.Remove(Guid);
        FailedMeshes.Remove(Guid);
        FailedMaterials.Remove(Guid);
        FailedAnimations.Remove(Guid);
        FailedSkeletons.Remove(Guid);
        const PTextureAssetHandle Texture = FindTexture(Guid);
        const PMeshAssetHandle Mesh = FindMesh(Guid);
        const PMaterialAssetHandle Material = FindMaterial(Guid);
        const PAnimationAssetHandle Animation = FindAnimation(Guid);
        const PSkeletonAssetHandle Skeleton = FindSkeleton(Guid);
        if (!Texture.IsValid() && !Mesh.IsValid() && !Material.IsValid() && !Animation.IsValid() && !Skeleton.IsValid())
        {
            continue;
        }
        const PAssetInfo* Info = Registry.Find(Guid);
        if (!Info)
        {
            PE_LOG(LogAsset, Warning, "The loaded asset {} is no longer in its source", Guid.ToString());
            continue;
        }
        const PResult<void> Result = Texture.IsValid()     ? ReloadTexture(Texture, *Info)
                                     : Mesh.IsValid()      ? ReloadMesh(Mesh, *Info)
                                     : Material.IsValid()  ? ReloadMaterial(Material, *Info)
                                     : Animation.IsValid() ? ReloadAnimation(Animation, *Info)
                                                           : ReloadSkeleton(Skeleton, *Info);
        if (!Result.IsOk())
        {
            PE_LOG(LogAsset, Error, "Failed to load {} again: {}", Info->VirtualPath, Result.GetError());
            continue;
        }
        PE_LOG(LogAsset, Info, "Loaded {} again", Info->VirtualPath);
    }
    ResolveMissing();
}

void PAssetManager::SetImporting(bool bInImporting)
{
    if (!std::exchange(bImporting, bInImporting) || bImporting)
    {
        return;
    }
    const bool bAllLoaded = FailedTextures.IsEmpty() && FailedMeshes.IsEmpty() && FailedMaterials.IsEmpty();
    if (bAllLoaded && FailedAnimations.IsEmpty() && FailedSkeletons.IsEmpty())
    {
        return;
    }
    ++OwnRevision;
    ++OwnTextureRevision;
    FailedTextures.Clear();
    FailedMeshes.Clear();
    FailedMaterials.Clear();
    FailedAnimations.Clear();
    FailedSkeletons.Clear();
}

PTextureAssetHandle PAssetManager::FindTexture(const PGuid& Guid) const
{
    const PTextureAssetHandle* Handle = GuidToTexture.Find(Guid);
    return Handle ? *Handle : PTextureAssetHandle();
}

const PTextureAsset& PAssetManager::GetTexture(PTextureAssetHandle Handle) const
{
    return Textures.Get(Handle);
}

PMeshAssetHandle PAssetManager::FindMesh(const PGuid& Guid) const
{
    const PMeshAssetHandle* Handle = GuidToMesh.Find(Guid);
    return Handle ? *Handle : PMeshAssetHandle();
}

const PMeshAsset& PAssetManager::GetMesh(PMeshAssetHandle Handle) const
{
    return Meshes.Get(Handle);
}

PMaterialAssetHandle PAssetManager::FindMaterial(const PGuid& Guid) const
{
    const PMaterialAssetHandle* Handle = GuidToMaterial.Find(Guid);
    return Handle ? *Handle : PMaterialAssetHandle();
}

const PMaterialAsset& PAssetManager::GetMaterial(PMaterialAssetHandle Handle) const
{
    return Materials.Get(Handle);
}

PAnimationAssetHandle PAssetManager::FindAnimation(const PGuid& Guid) const
{
    const PAnimationAssetHandle* Handle = GuidToAnimation.Find(Guid);
    return Handle ? *Handle : PAnimationAssetHandle();
}

const PAnimationAsset& PAssetManager::GetAnimation(PAnimationAssetHandle Handle) const
{
    return Animations.Get(Handle);
}

PSkeletonAssetHandle PAssetManager::FindSkeleton(const PGuid& Guid) const
{
    const PSkeletonAssetHandle* Handle = GuidToSkeleton.Find(Guid);
    return Handle ? *Handle : PSkeletonAssetHandle();
}

const PSkeletonAsset& PAssetManager::GetSkeleton(PSkeletonAssetHandle Handle) const
{
    return Skeletons.Get(Handle);
}

const PAssetRegistry& PAssetManager::GetRegistry() const
{
    return Registry;
}

uint64 PAssetManager::GetRevision() const
{
    return OwnRevision + Registry.GetRevision();
}

uint64 PAssetManager::GetTextureRevision() const
{
    return OwnTextureRevision + Registry.GetRevision();
}

void PAssetManager::UploadPending(PCommandList& List)
{
    if (PendingTextures.IsEmpty() && PendingMeshes.IsEmpty())
    {
        return;
    }

    List.BeginMarker("Asset Upload");
    for (const PPendingTexture& Pending : PendingTextures)
    {
        const PTextureHandle Texture = Pending.Handle;
        const PTextureData& Data = Pending.Data;
        for (int32 Mip = 0; Mip < Data.Mips.Num(); ++Mip)
        {
            List.UploadTexture(Texture, Mip, Data.Bytes.GetData() + Data.Mips[Mip].Offset, Data.Mips[Mip].RowPitch);
        }
        List.Transition(Texture, PTextureState::ShaderResource);
    }
    for (const PPendingMesh& Pending : PendingMeshes)
    {
        const PMeshAsset& Asset = Meshes.Get(Pending.Handle);
        for (int32 Stream = 0; Stream < PMeshAsset::StreamCount; ++Stream)
        {
            const PArray<uint8>& Bytes = Pending.Streams.Bytes[Stream];
            List.UploadBuffer(Asset.VertexBuffers[Stream], 0, Bytes.GetData(), static_cast<uint64>(Bytes.Num()));
        }
        List.UploadBuffer(
            Asset.IndexBuffer, 0, Pending.Indices.GetData(), Device.GetBuffer(Asset.IndexBuffer).GetDesc().Size);
        if (Asset.SkinBuffer.IsValid())
        {
            List.UploadBuffer(
                Asset.SkinBuffer, 0, Pending.SkinVertices.GetData(), Device.GetBuffer(Asset.SkinBuffer).GetDesc().Size);
        }
        if (Asset.MorphBuffer.IsValid())
        {
            List.UploadBuffer(
                Asset.MorphBuffer,
                0,
                Pending.MorphVertices.GetData(),
                Device.GetBuffer(Asset.MorphBuffer).GetDesc().Size);
        }
    }
    List.EndMarker();
    PendingTextures = PArray<PPendingTexture>();
    PendingMeshes = PArray<PPendingMesh>();
}

bool PAssetManager::IsMadeByCode(const PGuid& Guid) const
{
    const PAssetInfo* Info = Registry.Find(Guid);
    return Info && Info->SourcePath.IsEmpty();
}

bool PAssetManager::HasFailed(const PFailedAssets& Failed, const PGuid& Guid) const
{
    const bool* bWasRegistered = Failed.Find(Guid);
    return bWasRegistered && (*bWasRegistered || !Registry.Find(Guid));
}

void PAssetManager::LogFailedLoad(const PString& Text) const
{
    if (bImporting)
    {
        PE_LOG(LogAsset, Verbose, "{}", Text);
    }
    else
    {
        PE_LOG(LogAsset, Error, "{}", Text);
    }
}

const PAssetInfo* PAssetManager::FindInfo(const PGuid& Guid, PName Type) const
{
    const PAssetInfo* Info = Registry.Find(Guid);
    if (!Info)
    {
        LogFailedLoad(PString::Format("Failed to load a {}: No asset has the GUID {}", Type, Guid.ToString()));
        return nullptr;
    }
    if (Info->Type != Type)
    {
        PE_LOG(LogAsset, Error, "Failed to load {}: Its type is {}, not {}", Info->VirtualPath, Info->Type, Type);
        return nullptr;
    }
    return Info;
}

PResult<PTextureData> PAssetManager::ReadTexture(const PAssetInfo& Info) const
{
    PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(Info);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    return PTextureData::Deserialize(std::move(Bytes.GetValue()));
}

PResult<PMeshData> PAssetManager::ReadMesh(const PAssetInfo& Info) const
{
    const PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(Info);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    PResult<PMeshData> Data = PMeshData::Deserialize(Bytes.GetValue());
    if (!Data.IsOk())
    {
        return Data;
    }
    if (Data.GetValue().Positions.IsEmpty() || Data.GetValue().Indices.IsEmpty())
    {
        return PError{EmptyMeshError};
    }
    for (PMeshSection& Section : Data.GetValue().Sections)
    {
        ResolveOrWarn(Section.Material, Info);
    }
    return Data;
}

PResult<PMaterialData> PAssetManager::ReadMaterial(const PAssetInfo& Info) const
{
    const PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(Info);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    return PMaterialData::Deserialize(Bytes.GetValue());
}

void PAssetManager::ResolveTextures(PMaterialData& Data, const PAssetInfo& Owner) const
{
    for (PMaterialValue& Value : Data.Values)
    {
        ResolveOrWarn(Value.Texture, Owner);
    }
}

PResult<PAnimationData> PAssetManager::ReadAnimation(const PAssetInfo& Info) const
{
    const PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(Info);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    return PAnimationData::Deserialize(Bytes.GetValue());
}

PResult<PSkeletonData> PAssetManager::ReadSkeleton(const PAssetInfo& Info) const
{
    const PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(Info);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    return PSkeletonData::Deserialize(Bytes.GetValue());
}

PResult<void> PAssetManager::ReloadTexture(PTextureAssetHandle Handle, const PAssetInfo& Info)
{
    PResult<PTextureData> Data = ReadTexture(Info);
    if (!Data.IsOk())
    {
        return PError{Data.GetError()};
    }
    PTextureAsset& Asset = Textures.Get(Handle);
    RemovePending(PendingTextures, Asset.Texture);
    Device.DestroyTexture(Asset.Texture);
    Asset = MakeTexture(Info.Guid, Info.VirtualPath, Data.GetValue());
    PendingTextures.Add({Asset.Texture, std::move(Data.GetValue())});
    return {};
}

PResult<void> PAssetManager::ReloadMesh(PMeshAssetHandle Handle, const PAssetInfo& Info)
{
    PResult<PMeshData> Data = ReadMesh(Info);
    if (!Data.IsOk())
    {
        return PError{Data.GetError()};
    }
    RemovePending(PendingMeshes, Handle);
    PMeshAsset& Asset = Meshes.Get(Handle);
    DestroyBuffers(Asset);
    Asset = MakeMesh(Info.Guid, Info.VirtualPath, Data.GetValue());
    AddPendingMesh(Handle, std::move(Data.GetValue()));
    return {};
}

PResult<void> PAssetManager::ReloadMaterial(PMaterialAssetHandle Handle, const PAssetInfo& Info)
{
    PResult<PMaterialData> Data = ReadMaterial(Info);
    if (!Data.IsOk())
    {
        return PError{Data.GetError()};
    }
    PMaterialAsset& Asset = Materials.Get(Handle);
    const PString SavedText = std::move(Asset.SavedText);
    Asset.SavedText = PString();
    if (!SavedText.IsEmpty() && PJson::Write(Data.GetValue().ToJson()) == SavedText)
    {
        // The file is the one that SaveMaterial() wrote. Keep the changes since then.
        return {};
    }
    ResolveTextures(Data.GetValue(), Info);
    Asset.Surface = std::move(Data.GetValue().Surface);
    Asset.Values = std::move(Data.GetValue().Values);
    Asset.ShadingModel = std::move(Data.GetValue().ShadingModel);
    Asset.BlendMode = Data.GetValue().BlendMode;
    Asset.AlphaCutoff = Data.GetValue().AlphaCutoff;
    Asset.bTwoSided = Data.GetValue().bTwoSided;
    ++Asset.Revision;
    ++Asset.ChangeCount;
    Asset.SavedChangeCount = Asset.ChangeCount;
    return {};
}

PResult<void> PAssetManager::ReloadAnimation(PAnimationAssetHandle Handle, const PAssetInfo& Info)
{
    PResult<PAnimationData> Data = ReadAnimation(Info);
    if (!Data.IsOk())
    {
        return PError{Data.GetError()};
    }
    PAnimationAsset& Asset = Animations.Get(Handle);
    Asset.Data = std::move(Data.GetValue());
    ++Asset.Revision;
    return {};
}

PResult<void> PAssetManager::ReloadSkeleton(PSkeletonAssetHandle Handle, const PAssetInfo& Info)
{
    PResult<PSkeletonData> Data = ReadSkeleton(Info);
    if (!Data.IsOk())
    {
        return PError{Data.GetError()};
    }
    PSkeletonAsset& Asset = Skeletons.Get(Handle);
    const uint32 Revision = Asset.Revision + 1;
    Asset = MakeSkeleton(Info.Guid, std::move(Data.GetValue()));
    Asset.Revision = Revision;
    return {};
}

bool PAssetManager::Resolve(PAssetReference& Reference) const
{
    const PAssetInfo* Info = Registry.Resolve(Reference);
    if (Info)
    {
        Reference.Guid = Info->Guid;
    }
    return Info != nullptr;
}

void PAssetManager::ResolveOrWarn(PAssetReference& Reference, const PAssetInfo& Owner) const
{
    const bool bEmpty = !Reference.Guid.IsValid() && Reference.Path.IsEmpty();
    if (!bEmpty && !Resolve(Reference))
    {
        PE_LOG(
            LogAsset,
            Warning,
            "{}: No asset has the GUID {} or the path \"{}\"",
            Owner.VirtualPath,
            Reference.Guid.ToString(),
            Reference.Path);
    }
}

void PAssetManager::ResolveMissing()
{
    Meshes.ForEach(
        [this](PMeshAsset& Asset)
        {
            for (PMeshSection& Section : Asset.Sections)
            {
                Resolve(Section.Material);
            }
        });
    Materials.ForEach(
        [this](PMaterialAsset& Asset)
        {
            const bool bSaved = Asset.SavedChangeCount == Asset.ChangeCount;
            for (PMaterialValue& Value : Asset.Values)
            {
                const PGuid OldTexture = Value.Texture.Guid;
                Resolve(Value.Texture);
                Asset.ChangeCount += Value.Texture.Guid != OldTexture ? 1 : 0;
            }
            Asset.SavedChangeCount = bSaved ? Asset.ChangeCount : Asset.SavedChangeCount;
        });
}

PTextureHandle PAssetManager::CreateGpuTexture(PStringView Name, const PTextureData& Data, bool bIgnoreAlpha)
{
    PTextureDesc Desc;
    Desc.Width = Data.Width;
    Desc.Height = Data.Height;
    Desc.MipCount = Data.Mips.Num();
    Desc.Format = Data.Format;
    Desc.bIgnoreAlpha = bIgnoreAlpha;
    return Device.CreateTexture(Desc, Name);
}

PTextureAsset PAssetManager::MakeTexture(const PGuid& Guid, PStringView Name, const PTextureData& Data)
{
    PTextureAsset Asset;
    Asset.Guid = Guid;
    Asset.Width = Data.Width;
    Asset.Height = Data.Height;
    Asset.MipCount = Data.Mips.Num();
    Asset.Format = Data.Format;
    Asset.Content = Data.Content;
    Asset.Texture = CreateGpuTexture(Name, Data);
    return Asset;
}

PTextureAssetHandle PAssetManager::AddTexture(const PGuid& Guid, PStringView Name, PTextureData Data)
{
    const PTextureAssetHandle Handle = Textures.Add(MakeTexture(Guid, Name, Data));
    GuidToTexture.Add(Guid, Handle);
    PendingTextures.Add({Textures.Get(Handle).Texture, std::move(Data)});
    ++OwnTextureRevision;
    return Handle;
}

PMeshAsset PAssetManager::MakeMesh(const PGuid& Guid, PStringView Name, const PMeshData& Data)
{
    PMeshAsset Asset;
    Asset.Guid = Guid;
    Asset.VertexCount = Data.Positions.Num();
    Asset.IndexCount = Data.Indices.Num();
    Asset.Sections = Data.Sections;
    Asset.BoundsMin = Data.BoundsMin;
    Asset.BoundsMax = Data.BoundsMax;

    PBufferDesc Desc;
    Desc.Usage = PBufferUsage::ShaderResource;
    for (int32 Stream = 0; Stream < PMeshAsset::StreamCount; ++Stream)
    {
        Desc.Stride = PMeshStreams::Strides[Stream];
        Desc.Size = static_cast<uint64>(Asset.VertexCount) * Desc.Stride;
        Asset.VertexBuffers[Stream] = Device.CreateBuffer(Desc, PString::Format("{} Vertices {}", Name, Stream));
    }
    Desc.Stride = sizeof(uint32);
    Desc.Size = static_cast<uint64>(Asset.IndexCount) * Desc.Stride;
    Asset.IndexBuffer = Device.CreateBuffer(Desc, PString::Format("{} Indices", Name));
    if (!Data.SkinVertices.IsEmpty())
    {
        Desc.Stride = sizeof(PMeshSkinVertex);
        Desc.Size = static_cast<uint64>(Asset.VertexCount) * Desc.Stride;
        Asset.SkinBuffer = Device.CreateBuffer(Desc, PString::Format("{} Skin", Name));
        for (const PMeshSkinVertex& Vertex : Data.SkinVertices)
        {
            for (const uint16 Bone : Vertex.Bones)
            {
                Asset.BoneCount = PMath::Max(Asset.BoneCount, Bone + 1);
            }
        }
    }
    if (!Data.MorphTargets.IsEmpty())
    {
        Asset.MorphTargetCount = Data.MorphTargets.Num();
        Asset.DefaultMorphWeights = Data.DefaultMorphWeights;
        Desc.Stride = sizeof(PMeshMorphVertex);
        Desc.Size = static_cast<uint64>(Asset.VertexCount) * Asset.MorphTargetCount * Desc.Stride;
        Asset.MorphBuffer = Device.CreateBuffer(Desc, PString::Format("{} Morph Targets", Name));
    }
    return Asset;
}

PMeshAssetHandle PAssetManager::AddMesh(const PGuid& Guid, PStringView Name, PMeshData Data)
{
    const PMeshAssetHandle Handle = Meshes.Add(MakeMesh(Guid, Name, Data));
    GuidToMesh.Add(Guid, Handle);
    AddPendingMesh(Handle, std::move(Data));
    ++OwnRevision;
    return Handle;
}

void PAssetManager::AddPendingMesh(PMeshAssetHandle Handle, PMeshData Data)
{
    PPendingMesh& Pending = PendingMeshes.Emplace();
    Pending.Handle = Handle;
    Pending.Streams = PMeshStreams::Make(Data);
    Pending.Indices = std::move(Data.Indices);
    Pending.SkinVertices = std::move(Data.SkinVertices);
    Pending.MorphVertices = PMeshStreams::MakeMorphVertices(Data);
}

PMaterialAssetHandle PAssetManager::AddMaterial(const PGuid& Guid, PMaterialData Data)
{
    const PMaterialAssetHandle Handle = Materials.Add(
        {Guid,
         std::move(Data.Surface),
         std::move(Data.Values),
         std::move(Data.ShadingModel),
         Data.BlendMode,
         Data.AlphaCutoff,
         Data.bTwoSided});
    GuidToMaterial.Add(Guid, Handle);
    ++OwnRevision;
    return Handle;
}

void PAssetManager::DestroyBuffers(const PMeshAsset& Asset)
{
    for (const PBufferHandle Buffer : Asset.VertexBuffers)
    {
        Device.DestroyBuffer(Buffer);
    }
    Device.DestroyBuffer(Asset.IndexBuffer);
    if (Asset.SkinBuffer.IsValid())
    {
        Device.DestroyBuffer(Asset.SkinBuffer);
    }
    if (Asset.MorphBuffer.IsValid())
    {
        Device.DestroyBuffer(Asset.MorphBuffer);
    }
}

void PAssetManager::SetMaterialValue(PMaterialAssetHandle Handle, PMaterialValue NewValue)
{
    PMaterialAsset& Asset = Materials.Get(Handle);
    ++Asset.ChangeCount;
    for (PMaterialValue& Value : Asset.Values)
    {
        if (Value.Name == NewValue.Name)
        {
            Value = std::move(NewValue);
            return;
        }
    }
    Asset.Values.Add(std::move(NewValue));
}
