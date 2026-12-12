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
    // Which cache files the assets of the imported sources have now.
    struct PCurrentFiles
    {
        // Empty for an asset that is no longer in its source.
        PMap<PGuid, PString> Names;
        PArray<PString> Extensions;
    };

    // Returns false if the cache was up to date or the import failed.
    bool UpdateSource(const PAssetImporter& Importer, const PPath& SourceFile, PCurrentFiles& CurrentFiles) const;

    bool IsUpToDate(
        const PAssetImporter& Importer, const PString& SourcePath, const PAssetMeta& Meta, PImportRecord& Record) const;

    // Writes the cache files, the .pmeta and the record. Changes no files if the importer fails. Returns what was made,
    // for the log.
    PResult<PString> ImportSource(
        const PAssetImporter& Importer,
        const PPath& SourceFile,
        const PString& SourcePath,
        PAssetMeta& Meta,
        PImportRecord& OutRecord) const;

    void RemoveOldFiles(const PCurrentFiles& CurrentFiles) const;
    PPath GetRecordFile(const PString& SourcePath) const;

    PPath CacheDirectory;
    PArray<PUniquePtr<PAssetImporter>> Importers;
};
