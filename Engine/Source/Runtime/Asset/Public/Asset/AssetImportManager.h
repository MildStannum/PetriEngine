#pragma once

#include "Asset/AssetImporter.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"

struct PAssetInfo;
struct PAssetMeta;
struct PImportRecord;

// Keeps the cache of imported assets up to date with the source files.
class PAssetImportManager
{
public:
    explicit PAssetImportManager(const PPath& InCacheDirectory);

    void RegisterImporter(PUniquePtr<PAssetImporter> Importer);

    // Checks every source file in the directory and below it, and imports the ones whose cache is missing or old.
    // Creates and updates the .pmeta files. Call it before PAssetRegistry::ScanDirectory().
    // Does nothing if the directory does not exist. Returns the number of source files that were imported.
    int32 ImportDirectory(const PPath& Directory);

    // The cache file of an asset. Fails if the source was not imported or the file is damaged. A damaged file is
    // deleted, so that the next ImportDirectory() makes it again.
    PResult<PArray<uint8>> ReadCache(const PAssetInfo& Asset) const;

private:
    // The cache files of a GUID. More than one source can have the same GUID, if a source was copied with its .pmeta.
    struct PGuidFiles
    {
        // Whether a source with the GUID was imported, so that there can be old files.
        bool bImported = false;

        // The names of the files that the records of the sources refer to.
        PArray<PString> InUse;
    };

    struct PCacheUsage
    {
        void AddRecord(const PImportRecord& Record);
        void AddExtension(const PString& Extension);

        PMap<PGuid, PGuidFiles> Files;

        // Of the files that can be old.
        PArray<PString> Extensions;
    };

    // Returns false if the cache was up to date or the import failed.
    bool UpdateSource(const PAssetImporter& Importer, const PPath& SourceFile, PCacheUsage& Usage) const;

    bool IsUpToDate(
        const PAssetImporter& Importer, const PString& SourcePath, const PAssetMeta& Meta, PImportRecord& Record) const;

    // Writes the cache files, the .pmeta and the record. Changes no files if the importer fails. Returns what was made,
    // for the log. OldRecord is null if the source was not imported before.
    PResult<PString> ImportSource(
        const PAssetImporter& Importer,
        const PPath& SourceFile,
        const PString& SourcePath,
        const PImportRecord* OldRecord,
        PAssetMeta& Meta,
        PImportRecord& OutRecord) const;

    void RemoveOldFiles(const PCacheUsage& Usage) const;
    PPath GetRecordFile(const PString& SourcePath) const;

    PPath CacheDirectory;
    PArray<PUniquePtr<PAssetImporter>> Importers;
};
