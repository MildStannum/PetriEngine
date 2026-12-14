#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"

struct PFileInfo
{
    uint64 Size = 0;

    // An opaque value that changes when the file is written.
    int64 ModifiedTime = 0;

    friend bool operator==(const PFileInfo&, const PFileInfo&) = default;
};

struct PDirectoryEntry
{
    PPath Path;
    bool bDirectory = false;
};

class PFileSystem
{
public:
    static PResult<PArray<uint8>> ReadBytes(const PPath& Path);

    // Expects UTF-8 and drops the BOM. Line breaks are kept as they are.
    static PResult<PString> ReadText(const PPath& Path);

    // These replace an existing file and create missing parent directories.
    static PResult<void> WriteBytes(const PPath& Path, const void* Data, uint64 Size);
    static PResult<void> WriteText(const PPath& Path, PStringView Text);

    // Writes to a temporary file next to Path, then renames it over Path. A reader never sees a half-written file.
    // Without bReplace, fails if Path exists.
    static PResult<void> WriteBytesAtomic(const PPath& Path, const void* Data, uint64 Size, bool bReplace = true);

    // False when the path is not accessible.
    static bool Exists(const PPath& Path);
    static bool IsDirectory(const PPath& Path);
    static PResult<PFileInfo> GetFileInfo(const PPath& Path);

    // Path with the name of the file as it is on the disk, where the case can differ. Path if there is no file.
    static PPath GetPathOnDisk(const PPath& Path);

    // The files with the extension, such as ".txt", in the directory and everything below it. Ignores the case of the
    // extension. In the order of their paths, and without what cannot be accessed.
    static PArray<PPath> FindFiles(const PPath& Directory, PStringView Extension);

    // Every file and directory in the directory and below it. In the order of their paths, and without what cannot be
    // accessed.
    static PArray<PDirectoryEntry> FindEntries(const PPath& Directory);

    // Succeeds when the directory already exists.
    static PResult<void> CreateDirectories(const PPath& Path);

    // Fails if To exists or its directory does not.
    static PResult<void> Copy(const PPath& From, const PPath& To);

    // Removes a file or an empty directory. Succeeds when there is none.
    static PResult<void> Remove(const PPath& Path);
};
