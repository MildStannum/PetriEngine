#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"
#include "Core/Platform/FileWatcher.h"

class PEngine;

// An asset, a scene file, or a source file that has no asset yet or more than one.
struct PContentItem
{
    // Of scene files, which are no assets.
    inline static const PName SceneType = "Scene";

    PString Name;
    PString VirtualPath;

    // Empty for an asset made by code.
    PString FileName;

    // Empty for a source file.
    PName Type;

    // Invalid if it is no asset.
    PGuid Guid;

    // Of a source file with more than one.
    PArray<PContentItem> Assets;
};

struct PContentFolder
{
    PString Name;
    PString VirtualPath;

    // Empty if the folder is only a part of virtual paths.
    PPath Directory;

    // Indices into PContentTree::GetFolders().
    PArray<int32> Folders;
    PArray<PContentItem> Items;
};

// The folders of the content directory of the project, and the virtual folders of the other assets.
class PContentTree
{
public:
    // Virtual paths have no separator at the end.
    static constexpr const char* ProjectRoot = "/Project/Content";

    // Looks at the files again if something changed. Returns true if the folders are new, which makes the old indices
    // and pointers invalid.
    bool Update(PEngine& Engine);

    // The next Update() does not wait for the notice of the change.
    void Invalidate();

    const PArray<PContentFolder>& GetFolders() const;
    const PArray<int32>& GetRoots() const;

    // IndexNone if there is none.
    int32 FindFolder(PStringView VirtualPath) const;

private:
    bool HasFileChanges(double Seconds);
    void AddFiles(PEngine& Engine);
    void AddAssets(PEngine& Engine);
    int32 FindOrAddFolder(const PString& VirtualPath);
    PContentItem& AddSource(const PString& SourcePath);

    PArray<PContentFolder> Folders;
    PMap<PString, int32> FolderIndices;
    PArray<int32> Roots;

    // Made again when the directory appears.
    PUniquePtr<PFileWatcher> Watcher;
    double LastOpenSeconds = 0.0;
    double LastBuildSeconds = 0.0;
    uint64 RegistryRevision = 0;
    bool bChanged = true;
};
