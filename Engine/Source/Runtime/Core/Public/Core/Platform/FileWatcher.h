#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Path.h"

// Reports changed files without a thread of its own. Use it only on the thread that created it.
class PFileWatcher
{
public:
    static constexpr int32 BufferSize = 64 * 1024;

    // Watches the directory and everything below it.
    explicit PFileWatcher(const PPath& InDirectory);
    ~PFileWatcher();

    PFileWatcher(const PFileWatcher&) = delete;
    PFileWatcher& operator=(const PFileWatcher&) = delete;

    // False if the directory could not be opened, or could not be watched any longer.
    bool IsOpen() const;

    // Appends the files that were added, written, renamed or removed since the last call.
    // A renamed file is reported with both names. A directory that is moved is reported without the files in it.
    // Returns false if the system dropped changes. Treat every file as changed then.
    bool Poll(PArray<PPath>& OutChanged);

private:
    struct PState;

    bool Request();
    void ReadChanges(uint32 Size, PArray<PPath>& OutChanged) const;

    PPath Directory;

    // Invalid while the directory is not watched.
    PUniquePtr<PState> State;
};
