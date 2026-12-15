#include "Asset/AssetWatcher.h"

#include "Asset/AssetImportManager.h"
#include "Asset/AssetLog.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Core/Async/JobQueue.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/PlatformTime.h"

#include <utility>

PAssetWatcher::PAssetWatcher(
    PJobQueue& InJobQueue,
    PAssetImportManager& InImportManager,
    PAssetRegistry& InRegistry,
    PAssetManager& InAssetManager,
    const PArray<PPath>& InDirectories,
    bool bImported)
    : JobQueue(InJobQueue),
      ImportManager(InImportManager),
      Registry(InRegistry),
      AssetManager(InAssetManager),
      Directories(InDirectories),
      bCheckedOnce(bImported)
{
    for (const PPath& Directory : Directories)
    {
        const PUniquePtr<PFileWatcher>& Watcher = Watchers.Emplace(PUniquePtr<PFileWatcher>::Make(Directory));
        if (!Watcher->IsOpen())
        {
            PE_LOG(LogAsset, Info, "Not watching {} until it exists", Directory);
        }
    }
    AssetManager.SetImporting(!bCheckedOnce);
}

PAssetWatcher::~PAssetWatcher()
{
    Stop();
}

void PAssetWatcher::Stop()
{
    bStopping = true;
    std::unique_lock Lock(Mutex);
    Changed.notify_all();
    while (bImporting && !bJobDone)
    {
        Changed.wait(Lock);
    }
    for (const PUniquePtr<PPreparedImports>& Imports : Prepared)
    {
        ImportManager.RemoveOldFiles(*Imports);
    }
    Prepared.Clear();
}

void PAssetWatcher::Tick(double Seconds)
{
    CommitPrepared();
    if (!std::exchange(bTicked, true))
    {
        return;
    }
    bool bFound = HasChanges();
    if (Seconds - LastOpenSeconds >= RetryOpenSeconds)
    {
        LastOpenSeconds = Seconds;
        bFound |= UpdateWatchers();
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
    return bImporting || !bCheckedOnce;
}

bool PAssetWatcher::HasCheckedOnce() const
{
    return bCheckedOnce;
}

PImportProgress PAssetWatcher::GetProgress() const
{
    const std::scoped_lock Lock(Mutex);
    return Progress;
}

PString PAssetWatcher::GetStatusText() const
{
    if (!IsImporting())
    {
        return {};
    }
    const PImportProgress Current = GetProgress();
    if (Current.Source.IsEmpty())
    {
        return "Importing...";
    }
    return PString::Format("Importing {}/{}: {}", Current.DoneCount + 1, Current.Count, Current.Source);
}

void PAssetWatcher::StartImport()
{
    bImporting = true;
    AssetManager.SetImporting(true);
    StartSeconds = PPlatformTime::GetSeconds();
    {
        const std::scoped_lock Lock(Mutex);
        Progress = {};
    }
    JobQueue.Add(
        [this]()
        {
            for (const PPath& Directory : Directories)
            {
                Prepared.Emplace(ImportManager.CheckDirectory(Directory));
            }
            const int32 Count = CountImports();
            {
                const std::scoped_lock Lock(Mutex);
                Progress.Count = Count;
            }

            // Commits the sources that are gone before the others.
            if (Count > 0)
            {
                WaitForCommit();
            }
            for (const PUniquePtr<PPreparedImports>& Imports : Prepared)
            {
                while (!bStopping)
                {
                    const PPath* Next = ImportManager.FindNextImport(*Imports);
                    {
                        const std::scoped_lock Lock(Mutex);
                        Progress.Source = Next ? Next->GetFileName() : PString();
                    }

                    // Without imports left, it goes past the sources that are up to date.
                    const bool bImported = ImportManager.PrepareNext(*Imports, bStopping);
                    {
                        const std::scoped_lock Lock(Mutex);
                        Progress.Count = CountImports();
                        Progress.DoneCount += bImported ? 1 : 0;
                    }
                    if (!bImported)
                    {
                        break;
                    }
                    WaitForCommit();
                }
            }
            if (!bStopping)
            {
                WaitForCommit();
            }

            // The watcher can be destroyed as soon as the lock is released.
            const std::scoped_lock Lock(Mutex);
            bJobDone = true;
            Changed.notify_all();
        });
}

bool PAssetWatcher::WaitForCommit()
{
    std::unique_lock Lock(Mutex);
    bPrepared = true;
    while (bPrepared && !bStopping)
    {
        Changed.wait(Lock);
    }
    return !bStopping;
}

void PAssetWatcher::CommitPrepared()
{
    bool bDone = false;
    {
        const std::scoped_lock Lock(Mutex);
        bDone = !bPrepared && std::exchange(bJobDone, false);
        if (!bPrepared && !bDone)
        {
            return;
        }
    }
    if (bDone)
    {
        bImporting = false;
        const int32 Count = GetProgress().Count;
        Prepared.Clear();
        if (Count > 0)
        {
            const double Seconds = PPlatformTime::GetSeconds() - StartSeconds;
            PE_LOG(LogAsset, Info, "Checked the sources and imported {} in {:.1f} s", Count, Seconds);
        }
        bCheckedOnce = true;
        AssetManager.SetImporting(false);
        return;
    }

    // A source can move from one directory to another.
    PArray<PPath> RemovedMetaFiles;
    PArray<PPath> ChangedMetaFiles;
    PArray<PGuid> Assets;
    for (const PUniquePtr<PPreparedImports>& Imports : Prepared)
    {
        const PImportChanges Changes = ImportManager.Commit(*Imports);
        RemovedMetaFiles.Append(Changes.RemovedMetaFiles);
        ChangedMetaFiles.Append(Changes.ChangedMetaFiles);
        for (const PGuid& Guid : Changes.Assets)
        {
            if (!Assets.Contains(Guid))
            {
                Assets.Add(Guid);
            }
        }
    }
    Registry.UpdateSources(RemovedMetaFiles, ChangedMetaFiles);
    AssetManager.Reload(Assets);

    const std::scoped_lock Lock(Mutex);
    bPrepared = false;
    Changed.notify_all();
}

int32 PAssetWatcher::CountImports() const
{
    int32 Count = 0;
    for (const PUniquePtr<PPreparedImports>& Imports : Prepared)
    {
        Count += Imports->ImportCount;
    }
    return Count;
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

bool PAssetWatcher::UpdateWatchers()
{
    bool bUpdated = false;
    for (int32 Index = 0; Index < Directories.Num(); ++Index)
    {
        const bool bWasOpen = Watchers[Index]->IsOpen();
        if (bWasOpen && PFileSystem::IsDirectory(Directories[Index]))
        {
            continue;
        }
        Watchers[Index] = PUniquePtr<PFileWatcher>::Make(Directories[Index]);
        if (Watchers[Index]->IsOpen())
        {
            PE_LOG(LogAsset, Info, "Watching {}", Directories[Index]);
            bUpdated = true;
        }
        else if (bWasOpen)
        {
            PE_LOG(LogAsset, Info, "Not watching {} until it exists", Directories[Index]);
            bUpdated = true;
        }
    }
    return bUpdated;
}
