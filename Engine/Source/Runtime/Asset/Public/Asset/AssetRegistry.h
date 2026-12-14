#pragma once

#include "Asset/AssetReference.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"

struct PAssetInfo
{
    PGuid Guid;
    PName Type;
    PString Name;

    // "/Project/Content/Hero.glb:Mesh/Body", or a path under "/Engine/" for an asset made by code.
    PString VirtualPath;

    // The virtual path of the source file. Empty for an asset made by code.
    PString SourcePath;

    // Another value each time the source is imported. 0 for an asset made by code.
    uint64 Revision = 0;
};

// Knows every asset of the engine and the project by GUID and by virtual path.
// Not thread-safe. Pointers it returns are valid until an asset is registered or UpdateSources() is called.
class PAssetRegistry
{
public:
    // Registers the assets of every .pmeta in the directory and below it. Does nothing if the directory does not exist.
    // The directory must be inside the engine or the project directory.
    void ScanDirectory(const PPath& Directory);

    // Replaces the assets of the sources of these .pmeta files with the ones the files list now. Removes all old assets
    // before it adds any, so that GUIDs and paths can move between the sources. Keeps the old assets of a file that
    // cannot be read. Also tries again the files that were rejected before. Each error is logged once.
    void UpdateSources(const PArray<PPath>& RemovedMetaFiles, const PArray<PPath>& ChangedMetaFiles);

    // For assets made by code. Returns false and logs an error if the GUID or the virtual path is already registered.
    bool Register(const PAssetInfo& Info);

    const PAssetInfo* Find(const PGuid& Guid) const;
    const PAssetInfo* FindByPath(PStringView VirtualPath) const;

    // By GUID. By path, with a warning, only if the GUID is not registered. nullptr if neither is found.
    const PAssetInfo* Resolve(const PAssetReference& Reference) const;

    // The path is empty if the GUID is not registered.
    PAssetReference MakeReference(const PGuid& Guid) const;

    int32 Num() const;

    // Another value after each change of the assets.
    uint64 GetRevision() const;

    // In the order of the virtual paths. An empty Type gives every asset.
    PArray<PAssetInfo> GetAssets(PName Type = PName()) const;

    // "/Project/Content/Hero.glb", "Mesh", "Body" give "/Project/Content/Hero.glb:Mesh/Body".
    static PString MakeVirtualPath(PStringView SourcePath, PName Type, PStringView Name);

private:
    // A .pmeta that could not be read, or has an asset whose GUID or virtual path another asset has.
    struct PRejectedMetaFile
    {
        PPath Path;
        PArray<PString> Errors;
    };

    // Fails if the GUID or the virtual path is already registered.
    PResult<void> Add(const PAssetInfo& Info);

    void RemoveSources(const PArray<PString>& SourcePaths);

    PArray<PAssetInfo> Assets;
    uint64 Revision = 0;

    // Indices into Assets.
    PMap<PGuid, int32> GuidToIndex;
    PMap<PString, int32> PathToIndex;

    PArray<PRejectedMetaFile> RejectedMetaFiles;
};
