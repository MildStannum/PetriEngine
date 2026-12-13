#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"

struct PAssetInfo
{
    PGuid Guid;
    PName Type;
    PString Name;

    // "/Project/Content/Hero.glb:Mesh/Body", or a path under "/Engine/" for an asset made by code.
    PString VirtualPath;

    // The virtual path of the source file. Empty for an asset made by code.
    PString SourcePath;
};

// How a file refers to an asset. The path is for people.
struct PAssetReference
{
    PGuid Guid;
    PString Path;
};

// Knows every asset of the engine and the project by GUID and by virtual path.
// Not thread-safe. Pointers it returns are valid until an asset is registered or UpdateSource() is called.
class PAssetRegistry
{
public:
    // Registers the assets of every .pmeta in the directory and below it. Does nothing if the directory does not exist.
    // The directory must be inside the engine or the project directory.
    void ScanDirectory(const PPath& Directory);

    // Replaces the assets of the source of this .pmeta with the ones the file lists now. Removes them if the source or
    // the .pmeta is gone.
    void UpdateSource(const PPath& MetaFile);

    // For assets made by code. Returns false and logs an error if the GUID or the virtual path is already registered.
    bool Register(const PAssetInfo& Info);

    const PAssetInfo* Find(const PGuid& Guid) const;
    const PAssetInfo* FindByPath(PStringView VirtualPath) const;

    // By GUID. By path, with a warning, only if the GUID is not registered. nullptr if neither is found.
    const PAssetInfo* Resolve(const PAssetReference& Reference) const;

    // The path is empty if the GUID is not registered.
    PAssetReference MakeReference(const PGuid& Guid) const;

    int32 Num() const;

    // In the order of the virtual paths. An empty Type gives every asset.
    PArray<PAssetInfo> GetAssets(PName Type = PName()) const;

    // "/Project/Content/Hero.glb", "Mesh", "Body" give "/Project/Content/Hero.glb:Mesh/Body".
    static PString MakeVirtualPath(PStringView SourcePath, PName Type, PStringView Name);

private:
    void RegisterMetaFile(const PPath& MetaFile);
    void RemoveSource(const PString& SourcePath);

    PArray<PAssetInfo> Assets;

    // Indices into Assets.
    PMap<PGuid, int32> GuidToIndex;
    PMap<PString, int32> PathToIndex;
};
