#pragma once

#include "Asset/AnimationAsset.h"
#include "Asset/AnimationData.h"
#include "Asset/MaterialAsset.h"
#include "Asset/MeshAsset.h"
#include "Asset/MeshData.h"
#include "Asset/SkeletonAsset.h"
#include "Asset/SkeletonData.h"
#include "Asset/TextureAsset.h"
#include "Asset/TextureData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/HandlePool.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/StringView.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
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
    // Logs an error and returns an invalid handle if the asset is not a texture or has no usable cache. Later calls do
    // not log the error or read the cache again until the asset is registered or given to Reload().
    // Do not call it while a frame is recorded.
    PTextureAssetHandle LoadTexture(const PGuid& Guid);

    // For a texture made by code. Registers Info and loads Data as LoadTexture() does.
    // Returns an invalid handle if the registry refuses Info.
    PTextureAssetHandle CreateTexture(const PAssetInfo& Info, const PTextureData& Data);

    // For a texture that is no asset. It is not in the registry, and the caller destroys it. Drawable like the texture
    // of an asset.
    PTextureHandle CreateUnregisteredTexture(PStringView Name, PTextureData Data, bool bIgnoreAlpha = false);
    void DestroyUnregisteredTexture(PTextureHandle Texture);

    // Follow the same rules as the texture functions. A mesh without triangles is an error.
    PMeshAssetHandle LoadMesh(const PGuid& Guid);
    PMeshAssetHandle CreateMesh(const PAssetInfo& Info, const PMeshData& Data);

    // Destroys a loaded asset with its GPU resources. Its handle becomes invalid, and the next LoadTexture() or
    // LoadMesh() reads the cache again. What still uses the asset does that in its next frame.
    // An asset whose source was removed cannot be loaded again.
    // Returns false if the asset is not loaded or was made by code. Do not call these while a frame is recorded.
    bool UnloadTexture(const PGuid& Guid);
    bool UnloadMesh(const PGuid& Guid);

    // Follows the same rules as LoadTexture(). Does not load the textures of the material.
    PMaterialAssetHandle LoadMaterial(const PGuid& Guid);

    // For a material made by code. Registers Info. Returns an invalid handle if the registry refuses it.
    PMaterialAssetHandle CreateMaterial(const PAssetInfo& Info, const PMaterialData& Data);

    // Follows the same rules as LoadTexture().
    PAnimationAssetHandle LoadAnimation(const PGuid& Guid);
    PSkeletonAssetHandle LoadSkeleton(const PGuid& Guid);

    // Replaces or adds a value. Count is 1 or the number of components of the parameter.
    // Do not call it while a frame is recorded.
    void SetMaterialValue(PMaterialAssetHandle Handle, PStringView Name, const double* Components, int32 Count);

    // The same for a texture parameter.
    void SetMaterialTexture(PMaterialAssetHandle Handle, PStringView Name, const PGuid& Texture);

    // Removes the value, so that the parameter has the default of the surface. Does nothing if there is no such value.
    // Do not call it while a frame is recorded.
    void RemoveMaterialValue(PMaterialAssetHandle Handle, PStringView Name);

    // Name is the one of a registered shading model. Do not call it while a frame is recorded.
    void SetMaterialShadingModel(PMaterialAssetHandle Handle, PStringView Name);

    // Do not call these while a frame is recorded.
    void SetMaterialBlendMode(PMaterialAssetHandle Handle, PBlendMode BlendMode);
    void SetMaterialAlphaCutoff(PMaterialAssetHandle Handle, float AlphaCutoff);
    void SetMaterialTwoSided(PMaterialAssetHandle Handle, bool bTwoSided);

    // Replaces the material file with the current values. Fails if the material was made by code.
    // The values stay when the import of the new file loads the material again, even if they changed since.
    PResult<void> SaveMaterial(PMaterialAssetHandle Handle);

    // Loads the values of the material file again.
    void RevertMaterial(PMaterialAssetHandle Handle);

    // Loads again the loaded assets among these. The handles stay the same. Keeps the old one if it fails.
    // Also looks again for the assets that loaded assets refer to but that were not registered.
    // Do not call it while a frame is recorded.
    void Reload(const PArray<PGuid>& Assets);

    // While the sources are imported, the cache file of a registered asset can be missing, so a failed load is not an
    // error. Ending it loads again the assets that failed.
    void SetImporting(bool bInImporting);

    // Invalid if the asset is not loaded.
    PTextureAssetHandle FindTexture(const PGuid& Guid) const;

    // The result is valid until the next texture is loaded.
    const PTextureAsset& GetTexture(PTextureAssetHandle Handle) const;

    PMeshAssetHandle FindMesh(const PGuid& Guid) const;

    // The result is valid until the next mesh is loaded.
    const PMeshAsset& GetMesh(PMeshAssetHandle Handle) const;

    PMaterialAssetHandle FindMaterial(const PGuid& Guid) const;

    // The result is valid until the next material is loaded.
    const PMaterialAsset& GetMaterial(PMaterialAssetHandle Handle) const;

    PAnimationAssetHandle FindAnimation(const PGuid& Guid) const;

    // The result is valid until the next animation is loaded.
    const PAnimationAsset& GetAnimation(PAnimationAssetHandle Handle) const;

    PSkeletonAssetHandle FindSkeleton(const PGuid& Guid) const;

    // The result is valid until the next skeleton is loaded.
    const PSkeletonAsset& GetSkeleton(PSkeletonAssetHandle Handle) const;

    const PAssetRegistry& GetRegistry() const;

    // Another value after each change of what LoadMesh() and LoadMaterial() return, of the sections of a mesh, or of
    // the blend mode of a material.
    uint64 GetRevision() const;

    // Another value after each change of what LoadTexture() and FindTexture() return, or of the GPU texture of an
    // asset.
    uint64 GetTextureRevision() const;

    // Records the copies for the assets loaded since the last call. PEngine calls it right after BeginFrame().
    void UploadPending(PCommandList& List);

private:
    struct PPendingTexture
    {
        PTextureHandle Handle;
        PTextureData Data;
    };

    struct PPendingMesh
    {
        PMeshAssetHandle Handle;
        PMeshStreams Streams;
        PArray<uint32> Indices;
        PArray<PMeshSkinVertex> SkinVertices;
        PArray<PMeshMorphVertex> MorphVertices;
    };

    // The assets that could not be loaded, and whether they were registered then.
    using PFailedAssets = PMap<PGuid, bool>;

    // True if the asset is registered without a source file.
    bool IsMadeByCode(const PGuid& Guid) const;

    // False if the asset was registered after it failed.
    bool HasFailed(const PFailedAssets& Failed, const PGuid& Guid) const;

    // Logs an error and returns nullptr if the asset is not registered or has another type.
    const PAssetInfo* FindInfo(const PGuid& Guid, PName Type) const;

    // An error, unless the sources are imported.
    void LogFailedLoad(const PString& Text) const;

    PResult<PTextureData> ReadTexture(const PAssetInfo& Info) const;
    PResult<PMeshData> ReadMesh(const PAssetInfo& Info) const;

    // The references are the ones of the file. Call ResolveTextures() before using them.
    PResult<PMaterialData> ReadMaterial(const PAssetInfo& Info) const;
    void ResolveTextures(PMaterialData& Data, const PAssetInfo& Owner) const;
    PResult<PAnimationData> ReadAnimation(const PAssetInfo& Info) const;
    PResult<PSkeletonData> ReadSkeleton(const PAssetInfo& Info) const;

    PResult<void> ReloadTexture(PTextureAssetHandle Handle, const PAssetInfo& Info);
    PResult<void> ReloadMesh(PMeshAssetHandle Handle, const PAssetInfo& Info);
    PResult<void> ReloadMaterial(PMaterialAssetHandle Handle, const PAssetInfo& Info);
    PResult<void> ReloadAnimation(PAnimationAssetHandle Handle, const PAssetInfo& Info);
    PResult<void> ReloadSkeleton(PSkeletonAssetHandle Handle, const PAssetInfo& Info);

    // Replaces the GUID if only the path is registered. Returns false if neither is.
    bool Resolve(PAssetReference& Reference) const;

    // Resolve() with a warning if the asset is not registered. Owner is the asset that refers to it.
    void ResolveOrWarn(PAssetReference& Reference, const PAssetInfo& Owner) const;

    // For the loaded meshes and materials.
    void ResolveMissing();

    PTextureHandle CreateGpuTexture(PStringView Name, const PTextureData& Data, bool bIgnoreAlpha = false);

    // Creates the GPU texture.
    PTextureAsset MakeTexture(const PGuid& Guid, PStringView Name, const PTextureData& Data);
    PTextureAssetHandle AddTexture(const PGuid& Guid, PStringView Name, PTextureData Data);

    // Creates the GPU buffers.
    PMeshAsset MakeMesh(const PGuid& Guid, PStringView Name, const PMeshData& Data);
    PMeshAssetHandle AddMesh(const PGuid& Guid, PStringView Name, PMeshData Data);
    void AddPendingMesh(PMeshAssetHandle Handle, PMeshData Data);
    void DestroyBuffers(const PMeshAsset& Asset);

    PMaterialAssetHandle AddMaterial(const PGuid& Guid, PMaterialData Data);
    void SetMaterialValue(PMaterialAssetHandle Handle, PMaterialValue NewValue);

    PDevice& Device;
    PAssetRegistry& Registry;
    const PAssetImportManager& ImportManager;

    // Without the changes of the registry.
    uint64 OwnRevision = 0;
    uint64 OwnTextureRevision = 0;
    bool bImporting = false;
    PHandlePool<PTextureAsset> Textures;
    PMap<PGuid, PTextureAssetHandle> GuidToTexture;
    PArray<PPendingTexture> PendingTextures;
    PFailedAssets FailedTextures;
    PHandlePool<PMeshAsset> Meshes;
    PMap<PGuid, PMeshAssetHandle> GuidToMesh;
    PArray<PPendingMesh> PendingMeshes;
    PFailedAssets FailedMeshes;
    PHandlePool<PMaterialAsset> Materials;
    PMap<PGuid, PMaterialAssetHandle> GuidToMaterial;
    PFailedAssets FailedMaterials;
    PHandlePool<PAnimationAsset> Animations;
    PMap<PGuid, PAnimationAssetHandle> GuidToAnimation;
    PFailedAssets FailedAnimations;
    PHandlePool<PSkeletonAsset> Skeletons;
    PMap<PGuid, PSkeletonAssetHandle> GuidToSkeleton;
    PFailedAssets FailedSkeletons;
};
