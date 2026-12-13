#pragma once

#include "Core/Containers/Array.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Path.h"
#include "Core/Platform/FileWatcher.h"

#include <condition_variable>
#include <mutex>

class PAssetImportManager;
class PAssetManager;
class PAssetRegistry;
class PJobQueue;
struct PPreparedImports;

// Imports again in the background when a file under the content directories changes. A directory can be created later.
class PAssetWatcher
{
public:
    // Large files take a while to write.
    static constexpr double SettleSeconds = 0.5;

    // Between two checks whether the directories exist.
    static constexpr double RetryOpenSeconds = 1.0;

    // Everything must outlive the watcher.
    PAssetWatcher(
        PJobQueue& InJobQueue,
        PAssetImportManager& InImportManager,
        PAssetRegistry& InRegistry,
        PAssetManager& InAssetManager,
        const PArray<PPath>& InDirectories);

    // Waits for the running import and drops its result.
    ~PAssetWatcher();

    PAssetWatcher(const PAssetWatcher&) = delete;
    PAssetWatcher& operator=(const PAssetWatcher&) = delete;

    // Call once per frame on the frame thread, outside PDevice::BeginFrame() and EndFrame() and before the application
    // updates. Seconds is the current time.
    void Tick(double Seconds);

    bool IsImporting() const;

private:
    void StartImport();

    // Does nothing while the import is running.
    void FinishImport();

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

    // Something changed after the last import started. The first Tick() checks what changed during the startup.
    bool bChanged = true;
    double LastChangeSeconds = -SettleSeconds;

    bool bImporting = false;

    // One for each directory. Written by the job.
    PArray<PUniquePtr<PPreparedImports>> Prepared;

    // Guards bPrepared.
    std::mutex Mutex;
    std::condition_variable PreparedChanged;
    bool bPrepared = false;
};
