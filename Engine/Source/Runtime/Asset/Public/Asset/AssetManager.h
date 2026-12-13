#pragma once

#include "Asset/TextureAsset.h"
#include "Asset/TextureData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/HandlePool.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/StringView.h"
#include "Core/Misc/Guid.h"
#include "Core/Result.h"

class PAssetImportManager;
class PAssetRegistry;
class PCommandList;
class PDevice;
struct PAssetInfo;

// Keeps the loaded assets and their GPU resources. Use it only on the thread that runs the frames.
class PAssetManager
{
public:
    PAssetManager(PDevice& InDevice, PAssetRegistry& InRegistry, const PAssetImportManager& InImportManager);
    ~PAssetManager();

    PAssetManager(const PAssetManager&) = delete;
    PAssetManager& operator=(const PAssetManager&) = delete;

    // Reads the cache and creates the GPU texture. Returns the same handle for an asset that is already loaded.
    // Logs an error and returns an invalid handle if the asset is not a texture or has no usable cache.
    // Do not call it while a frame is recorded.
    PTextureAssetHandle LoadTexture(const PGuid& Guid);

    // For a texture made by code. Registers Info and loads Data as LoadTexture() does.
    // Returns an invalid handle if the registry refuses Info.
    PTextureAssetHandle CreateTexture(const PAssetInfo& Info, const PTextureData& Data);

    // Loads again the loaded assets among these. The handles stay the same. Keeps the old one if it fails.
    // Do not call it while a frame is recorded.
    void Reload(const PArray<PGuid>& Assets);

    // Invalid if the asset is not loaded.
    PTextureAssetHandle FindTexture(const PGuid& Guid) const;

    // The result is valid until the next texture is loaded.
    const PTextureAsset& GetTexture(PTextureAssetHandle Handle) const;

    // Records the copies for the textures loaded since the last call. PEngine calls it right after BeginFrame().
    void UploadPending(PCommandList& List);

private:
    struct PPendingTexture
    {
        PTextureAssetHandle Handle;
        PTextureData Data;
    };

    PResult<PTextureData> ReadTexture(const PAssetInfo& Info) const;

    // Creates the GPU texture.
    PTextureAsset MakeTexture(const PGuid& Guid, PStringView Name, const PTextureData& Data);
    PTextureAssetHandle AddTexture(const PGuid& Guid, PStringView Name, PTextureData Data);

    PDevice& Device;
    PAssetRegistry& Registry;
    const PAssetImportManager& ImportManager;
    PHandlePool<PTextureAsset> Textures;
    PMap<PGuid, PTextureAssetHandle> GuidToTexture;
    PArray<PPendingTexture> PendingTextures;
};
