#include "ContentTree.h"

#include "Asset/AssetImportManager.h"
#include "Asset/AssetRegistry.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/PlatformTime.h"
#include "Launch/Engine.h"
#include "Scene/SceneFile.h"

#include <utility>

namespace
{
// "/Project/Content/Hero.glb" gives "/Project/Content". Empty for a root.
PString GetParentPath(PStringView VirtualPath)
{
    for (int32 Index = VirtualPath.Length() - 1; Index > 0; --Index)
    {
        if (VirtualPath[Index] == '/')
        {
            return PString(PStringView(VirtualPath.GetData(), Index));
        }
    }
    return PString();
}

PString GetLastName(PStringView VirtualPath)
{
    const int32 ParentLength = GetParentPath(VirtualPath).Length();
    return PString(VirtualPath.RightChop(VirtualPath.StartsWith("/") || ParentLength > 0 ? ParentLength + 1 : 0));
}
}

bool PContentTree::Update(PEngine& Engine)
{
    // Many files can change one after the other.
    constexpr double MinBuildInterval = 0.25;

    const double Seconds = PPlatformTime::GetSeconds();
    bChanged |= HasFileChanges(Seconds);
    bChanged |= RegistryRevision != Engine.GetAssetRegistry().GetRevision();
    if (!bChanged || Seconds - LastBuildSeconds < MinBuildInterval)
    {
        return false;
    }
    bChanged = false;
    LastBuildSeconds = Seconds;
    RegistryRevision = Engine.GetAssetRegistry().GetRevision();

    Folders.Clear();
    FolderIndices.Clear();
    Roots.Clear();
    AddFiles(Engine);
    AddAssets(Engine);
    return true;
}

void PContentTree::Invalidate()
{
    bChanged = true;
    LastBuildSeconds = 0.0;
}

const PArray<PContentFolder>& PContentTree::GetFolders() const
{
    return Folders;
}

const PArray<int32>& PContentTree::GetRoots() const
{
    return Roots;
}

int32 PContentTree::FindFolder(PStringView VirtualPath) const
{
    const int32* Index = FolderIndices.Find(PString(VirtualPath));
    return Index ? *Index : IndexNone;
}

bool PContentTree::HasFileChanges(double Seconds)
{
    constexpr double OpenInterval = 1.0;

    bool bFound = false;
    if (!Watcher || Seconds - LastOpenSeconds >= OpenInterval)
    {
        LastOpenSeconds = Seconds;
        const PPath Directory = PPaths::GetProjectContentDir();

        // A watcher would follow a directory that is moved.
        const bool bWasOpen = Watcher && Watcher->IsOpen();
        if (!bWasOpen || !PFileSystem::IsDirectory(Directory))
        {
            Watcher = PUniquePtr<PFileWatcher>::Make(Directory);
            bFound = bWasOpen || Watcher->IsOpen();
        }
    }
    PArray<PPath> Paths;
    bFound |= !Watcher->Poll(Paths);
    return bFound || !Paths.IsEmpty();
}

void PContentTree::AddFiles(PEngine& Engine)
{
    const PPath Directory = PPaths::GetProjectContentDir();
    Folders[FindOrAddFolder(ProjectRoot)].Directory = Directory;
    for (const PDirectoryEntry& Entry : PFileSystem::FindEntries(Directory))
    {
        const bool bScene = PStringView(Entry.Path.GetExtension()).EqualsIgnoreCase(PSceneFile::Extension);
        if (!Entry.bDirectory && !bScene && !Engine.GetAssetImportManager().CanImport(Entry.Path))
        {
            continue;
        }
        const PResult<PString> VirtualPath = PPaths::ToVirtualPath(Entry.Path);
        if (!VirtualPath.IsOk())
        {
            continue;
        }
        if (Entry.bDirectory)
        {
            Folders[FindOrAddFolder(VirtualPath.GetValue())].Directory = Entry.Path;
            continue;
        }
        PContentItem& Item = AddSource(VirtualPath.GetValue());
        if (bScene)
        {
            Item.Name = Entry.Path.GetStem();
            Item.Type = PContentItem::SceneType;
        }
    }
}

void PContentTree::AddAssets(PEngine& Engine)
{
    struct PPlace
    {
        int32 Folder = IndexNone;
        int32 Item = IndexNone;
    };
    PMap<PString, PPlace> Sources;
    for (int32 FolderIndex = 0; FolderIndex < Folders.Num(); ++FolderIndex)
    {
        const PArray<PContentItem>& Items = Folders[FolderIndex].Items;
        for (int32 ItemIndex = 0; ItemIndex < Items.Num(); ++ItemIndex)
        {
            Sources.Add(Items[ItemIndex].VirtualPath, {FolderIndex, ItemIndex});
        }
    }

    for (const PAssetInfo& Info : Engine.GetAssetRegistry().GetAssets())
    {
        PContentItem Asset;
        Asset.Name = Info.Name;
        Asset.VirtualPath = Info.VirtualPath;
        Asset.Type = Info.Type;
        Asset.Guid = Info.Guid;
        if (Info.SourcePath.IsEmpty())
        {
            Folders[FindOrAddFolder(GetParentPath(Info.VirtualPath))].Items.Add(std::move(Asset));
            continue;
        }
        const PPlace* Place = Sources.Find(Info.SourcePath);
        if (!Place)
        {
            if (PStringView(Info.SourcePath).StartsWith(PString(ProjectRoot) + "/"))
            {
                // The file is gone, and the registry does not know it yet.
                continue;
            }
            AddSource(Info.SourcePath);
            const int32 Folder = FindFolder(GetParentPath(Info.SourcePath));
            Place = &Sources.Add(Info.SourcePath, {Folder, Folders[Folder].Items.Num() - 1});
        }
        PContentItem& Source = Folders[Place->Folder].Items[Place->Item];
        Asset.FileName = Source.FileName;
        Source.Assets.Add(std::move(Asset));
    }

    for (PContentFolder& Folder : Folders)
    {
        for (PContentItem& Item : Folder.Items)
        {
            if (Item.Assets.Num() == 1)
            {
                PContentItem Asset = std::move(Item.Assets[0]);
                Item = std::move(Asset);
            }
        }
    }
}

int32 PContentTree::FindOrAddFolder(const PString& VirtualPath)
{
    if (const int32* Found = FolderIndices.Find(VirtualPath))
    {
        return *Found;
    }
    PContentFolder Folder;
    Folder.VirtualPath = VirtualPath;
    const PString Parent = GetParentPath(VirtualPath);
    const bool bRoot = Parent.IsEmpty() || VirtualPath == ProjectRoot;
    if (VirtualPath == ProjectRoot)
    {
        Folder.Name = "Project";
    }
    else if (VirtualPath == "/Project")
    {
        // The assets that the code of the project makes.
        Folder.Name = "Project (Code)";
    }
    else
    {
        Folder.Name = GetLastName(VirtualPath);
    }

    const int32 ParentIndex = bRoot ? IndexNone : FindOrAddFolder(Parent);
    const int32 Index = Folders.Add(std::move(Folder));
    FolderIndices.Add(VirtualPath, Index);
    (bRoot ? Roots : Folders[ParentIndex].Folders).Add(Index);
    return Index;
}

PContentItem& PContentTree::AddSource(const PString& SourcePath)
{
    PContentItem Item;
    Item.Name = GetLastName(SourcePath);
    Item.FileName = Item.Name;
    Item.VirtualPath = SourcePath;
    PArray<PContentItem>& Items = Folders[FindOrAddFolder(GetParentPath(SourcePath))].Items;
    Items.Add(std::move(Item));
    return Items.Last();
}
