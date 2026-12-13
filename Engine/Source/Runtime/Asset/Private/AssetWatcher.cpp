#include "Asset/AssetWatcher.h"

#include "Asset/AssetImportManager.h"
#include "Asset/AssetLog.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Core/Async/JobQueue.h"

#include <utility>

PAssetWatcher::PAssetWatcher(
    PJobQueue& InJobQueue,
    PAssetImportManager& InImportManager,
    PAssetRegistry& InRegistry,
    PAssetManager& InAssetManager,
    const PArray<PPath>& InDirectories)
    : JobQueue(InJobQueue),
      ImportManager(InImportManager),
      Registry(InRegistry),
      AssetManager(InAssetManager),
      Directories(InDirectories)
{
    for (const PPath& Directory : Directories)
    {
        const PUniquePtr<PFileWatcher>& Watcher = Watchers.Emplace(PUniquePtr<PFileWatcher>::Make(Directory));
        if (!Watcher->IsOpen())
        {
            PE_LOG(LogAsset, Info, "Not watching {} until it exists", Directory);
        }
    }
}

PAssetWatcher::~PAssetWatcher()
{
    std::unique_lock Lock(Mutex);
    while (bImporting && !bPrepared)
    {
        PreparedChanged.wait(Lock);
    }
}

void PAssetWatcher::Tick(double Seconds)
{
    FinishImport();
    bool bFound = HasChanges();
    if (Seconds - LastOpenSeconds >= RetryOpenSeconds)
    {
        LastOpenSeconds = Seconds;
        bFound |= OpenWatchers();
    }
    if (bFound)
    {
        bChanged = true;
        LastChangeSeconds = Seconds;
    }
    if (bChanged && !bImporting && Seconds - LastChangeSeconds >= SettleSeconds)
    {
        bChanged = false;
        StartImport();
    }
}

bool PAssetWatcher::IsImporting() const
{
    return bImporting;
}

void PAssetWatcher::StartImport()
{
    bImporting = true;
    JobQueue.Add(
        [this]()
        {
            for (const PPath& Directory : Directories)
            {
                Prepared.Add(ImportManager.PrepareDirectory(Directory));
            }

            // The watcher can be destroyed as soon as the lock is released.
            const std::scoped_lock Lock(Mutex);
            bPrepared = true;
            PreparedChanged.notify_one();
        });
}

void PAssetWatcher::FinishImport()
{
    {
        const std::scoped_lock Lock(Mutex);
        if (!std::exchange(bPrepared, false))
        {
            return;
        }
    }
    bImporting = false;
    for (const PUniquePtr<PPreparedImports>& Imports : Prepared)
    {
        const PImportChanges Changes = ImportManager.Commit(*Imports);
        for (const PPath& MetaFile : Changes.MetaFiles)
        {
            Registry.UpdateSource(MetaFile);
        }
        AssetManager.Reload(Changes.Assets);
    }
    Prepared.Clear();
}

bool PAssetWatcher::HasChanges() const
{
    bool bFound = false;
    for (const PUniquePtr<PFileWatcher>& Watcher : Watchers)
    {
        PArray<PPath> Paths;
        bFound |= !Watcher->Poll(Paths);
        for (const PPath& Path : Paths)
        {
            // Made by PFileSystem::WriteBytesAtomic(). A .pmeta that cannot be written would start an import forever.
            bFound |= !(Path.GetExtension() == ".tmp");
        }
    }
    return bFound;
}

bool PAssetWatcher::OpenWatchers()
{
    bool bOpened = false;
    for (int32 Index = 0; Index < Directories.Num(); ++Index)
    {
        if (Watchers[Index]->IsOpen())
        {
            continue;
        }
        Watchers[Index] = PUniquePtr<PFileWatcher>::Make(Directories[Index]);
        if (Watchers[Index]->IsOpen())
        {
            PE_LOG(LogAsset, Info, "Watching {}", Directories[Index]);
            bOpened = true;
        }
    }
    return bOpened;
}
