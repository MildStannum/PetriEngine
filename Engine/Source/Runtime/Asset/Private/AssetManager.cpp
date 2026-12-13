#include "Asset/AssetManager.h"

#include "Asset/AssetImportManager.h"
#include "Asset/AssetLog.h"
#include "Asset/AssetRegistry.h"
#include "Core/Assert.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

#include <utility>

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
}

PTextureAssetHandle PAssetManager::LoadTexture(const PGuid& Guid)
{
    PE_ASSERT(!Device.IsInFrame());
    const PTextureAssetHandle Loaded = FindTexture(Guid);
    if (Loaded.IsValid())
    {
        return Loaded;
    }

    const PAssetInfo* Info = Registry.Find(Guid);
    if (!Info)
    {
        PE_LOG(LogAsset, Error, "Failed to load a texture: No asset has the GUID {}", Guid.ToString());
        return {};
    }
    if (Info->Type != PTextureData::TypeName)
    {
        PE_LOG(
            LogAsset,
            Error,
            "Failed to load {}: Its type is {}, not {}",
            Info->VirtualPath,
            Info->Type.ToString(),
            PTextureData::TypeName.ToString());
        return {};
    }

    PResult<PTextureData> Data = ReadTexture(*Info);
    if (!Data.IsOk())
    {
        PE_LOG(LogAsset, Error, "Failed to load {}: {}", Info->VirtualPath, Data.GetError());
        return {};
    }
    return AddTexture(Guid, Info->VirtualPath, std::move(Data.GetValue()));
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

void PAssetManager::Reload(const PArray<PGuid>& Assets)
{
    PE_ASSERT(!Device.IsInFrame());
    for (const PGuid& Guid : Assets)
    {
        const PTextureAssetHandle Handle = FindTexture(Guid);
        if (!Handle.IsValid())
        {
            continue;
        }
        const PAssetInfo* Info = Registry.Find(Guid);
        if (!Info)
        {
            PE_LOG(LogAsset, Warning, "The loaded texture {} is no longer in its source", Guid.ToString());
            continue;
        }
        PResult<PTextureData> Data = ReadTexture(*Info);
        if (!Data.IsOk())
        {
            PE_LOG(LogAsset, Error, "Failed to load {} again: {}", Info->VirtualPath, Data.GetError());
            continue;
        }

        // The old one may not have been uploaded yet.
        for (int32 Index = PendingTextures.Num() - 1; Index >= 0; --Index)
        {
            if (PendingTextures[Index].Handle == Handle)
            {
                PendingTextures.RemoveAt(Index);
            }
        }
        PTextureAsset& Asset = Textures.Get(Handle);
        Device.DestroyTexture(Asset.Texture);
        Asset = MakeTexture(Guid, Info->VirtualPath, Data.GetValue());
        PendingTextures.Add({Handle, std::move(Data.GetValue())});
        PE_LOG(LogAsset, Info, "Loaded {} again", Info->VirtualPath);
    }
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

void PAssetManager::UploadPending(PCommandList& List)
{
    if (PendingTextures.IsEmpty())
    {
        return;
    }

    List.BeginMarker("Asset Upload");
    for (const PPendingTexture& Pending : PendingTextures)
    {
        const PTextureHandle Texture = Textures.Get(Pending.Handle).Texture;
        const PTextureData& Data = Pending.Data;
        for (int32 Mip = 0; Mip < Data.Mips.Num(); ++Mip)
        {
            List.UploadTexture(Texture, Mip, Data.Bytes.GetData() + Data.Mips[Mip].Offset, Data.Mips[Mip].RowPitch);
        }
        List.Transition(Texture, PTextureState::ShaderResource);
    }
    List.EndMarker();
    PendingTextures = PArray<PPendingTexture>();
}

PResult<PTextureData> PAssetManager::ReadTexture(const PAssetInfo& Info) const
{
    const PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(Info);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    return PTextureData::Deserialize(Bytes.GetValue());
}

PTextureAsset PAssetManager::MakeTexture(const PGuid& Guid, PStringView Name, const PTextureData& Data)
{
    PTextureDesc Desc;
    Desc.Width = Data.Width;
    Desc.Height = Data.Height;
    Desc.MipCount = Data.Mips.Num();
    Desc.Format = Data.Format;

    PTextureAsset Asset;
    Asset.Guid = Guid;
    Asset.Width = Data.Width;
    Asset.Height = Data.Height;
    Asset.MipCount = Data.Mips.Num();
    Asset.Format = Data.Format;
    Asset.Content = Data.Content;
    Asset.Texture = Device.CreateTexture(Desc, Name);
    return Asset;
}

PTextureAssetHandle PAssetManager::AddTexture(const PGuid& Guid, PStringView Name, PTextureData Data)
{
    const PTextureAssetHandle Handle = Textures.Add(MakeTexture(Guid, Name, Data));
    GuidToTexture.Add(Guid, Handle);
    PendingTextures.Add({Handle, std::move(Data)});
    return Handle;
}
