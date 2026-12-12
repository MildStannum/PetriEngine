#include "Asset/AssetManager.h"

#include "Asset/AssetImportManager.h"
#include "Asset/AssetLog.h"
#include "Asset/AssetRegistry.h"
#include "Core/Assert.h"
#include "Core/Result.h"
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

    const PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(*Info);
    if (!Bytes.IsOk())
    {
        PE_LOG(LogAsset, Error, "Failed to load {}: {}", Info->VirtualPath, Bytes.GetError());
        return {};
    }
    PResult<PTextureData> Data = PTextureData::Deserialize(Bytes.GetValue());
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

PTextureAssetHandle PAssetManager::AddTexture(const PGuid& Guid, PStringView Name, PTextureData Data)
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

    const PTextureAssetHandle Handle = Textures.Add(std::move(Asset));
    GuidToTexture.Add(Guid, Handle);
    PendingTextures.Add({Handle, std::move(Data)});
    return Handle;
}
