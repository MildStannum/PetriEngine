#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Path.h"
#include "Core/Platform/FileWatcher.h"

#include <atomic>
#include <condition_variable>
#include <mutex>

class PAssetImportManager;
class PAssetManager;
class PAssetRegistry;
class PJobQueue;
struct PPreparedImports;

// What a check of the sources has done.
struct PImportProgress
{
    // The source that is imported now. Empty while the sources are checked.
    PString Source;

    // The sources that were imported, and the ones that need an import.
    int32 DoneCount = 0;
    int32 Count = 0;
};

// Imports in the background the sources under the content directories: once after the first frame, and again when a
// file changes. Commits each source that was imported before it imports the next one. A directory can be created
// later.
class PAssetWatcher
{
public:
    // Large files take a while to write.
    static constexpr double SettleSeconds = 0.5;

    // Between two checks whether the directories exist.
    static constexpr double RetryOpenSeconds = 1.0;

    // Everything must outlive the watcher. bImported tells that the directories were imported before, so that
    // HasCheckedOnce() is true from the start.
    PAssetWatcher(
        PJobQueue& InJobQueue,
        PAssetImportManager& InImportManager,
        PAssetRegistry& InRegistry,
        PAssetManager& InAssetManager,
        const PArray<PPath>& InDirectories,
        bool bImported);

    // Calls Stop().
    ~PAssetWatcher();

    PAssetWatcher(const PAssetWatcher&) = delete;
    PAssetWatcher& operator=(const PAssetWatcher&) = delete;

    // Call once per frame on the frame thread, outside PDevice::BeginFrame() and EndFrame() and before the application
    // updates. Seconds is the current time. The first call does not start the first check, so that it does not delay
    // the first frame.
    void Tick(double Seconds);

    // Stops the running import soon, waits for it, and drops what is not committed. Call it before what waits on the
    // jobs of the queue, as an import can hold a thread of the queue. Tick() must not be called after it.
    void Stop();

    // Also true until the first check starts.
    bool IsImporting() const;

    // Whether the first check has ended. Until then, an asset can be missing from the registry, or its cache.
    bool HasCheckedOnce() const;

    // Of the running check.
    PImportProgress GetProgress() const;

    // "Importing 3/12: Wood.png", or "Importing..." while the sources are checked. Empty if IsImporting() is false.
    PString GetStatusText() const;

private:
    void StartImport();

    // Commits what the job prepared, and lets it go on.
    void CommitPrepared();

    // Waits on the job until the frame thread has committed what was prepared. Returns false if the watcher stops.
    bool WaitForCommit();

    // Of the prepared imports.
    int32 CountImports() const;

    bool HasChanges() const;

    // Starts to watch the directories that appeared, and stops to watch the ones that are gone. A watcher would follow
    // a directory that is moved. Returns true if there was one.
    bool UpdateWatchers();

    PJobQueue& JobQueue;
    PAssetImportManager& ImportManager;
    PAssetRegistry& Registry;
    PAssetManager& AssetManager;

    PArray<PPath> Directories;

    // One for each directory. Not open if the directory does not exist.
    PArray<PUniquePtr<PFileWatcher>> Watchers;
    double LastOpenSeconds = 0.0;

    // Something changed after the last import started. The first check finds what changed while the engine was off.
    bool bChanged = true;
    double LastChangeSeconds = -SettleSeconds;
    bool bTicked = false;

    bool bImporting = false;
    bool bCheckedOnce = false;
    double StartSeconds = 0.0;

    // One for each directory. Written by the job, and by the frame thread while the job waits.
    PArray<PUniquePtr<PPreparedImports>> Prepared;

    std::atomic<bool> bStopping = false;

    // Guards what follows.
    mutable std::mutex Mutex;
    std::condition_variable Changed;
    bool bPrepared = false;
    bool bJobDone = false;
    PImportProgress Progress;
};
