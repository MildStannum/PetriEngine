#pragma once

#include "Asset/AssetImporter.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"

#include <mutex>

struct PAssetInfo;
struct PAssetMeta;
struct PAssetReference;
struct PGeneratedMaterial;
struct PImportRecord;
struct PPreparedSource;

// What PAssetImportManager::PrepareDirectory() made. Opaque outside the manager.
struct PPreparedImports
{
    PPreparedImports();

    // Removes the new cache files that were not committed.
    ~PPreparedImports();

    PPreparedImports(const PPreparedImports&) = delete;
    PPreparedImports& operator=(const PPreparedImports&) = delete;

    PPath Directory;

    // Every source in the directory, also the ones that were up to date.
    PArray<PPreparedSource> Sources;
};

// What changed when prepared imports were committed.
struct PImportChanges
{
    // The .pmeta files of the sources that are gone. One may still exist, if only the case of the name changed.
    PArray<PPath> RemovedMetaFiles;

    // The .pmeta files of the sources that were imported or added.
    PArray<PPath> ChangedMetaFiles;

    // The assets of those sources, and the ones that are gone.
    PArray<PGuid> Assets;

    int32 ImportedSources = 0;
};

// Keeps the cache of imported assets up to date with the source files.
class PAssetImportManager
{
public:
    explicit PAssetImportManager(const PPath& InCacheDirectory);

    void RegisterImporter(PUniquePtr<PAssetImporter> Importer);

    // Whether an importer reads files with this extension. The file does not have to exist.
    bool CanImport(const PPath& File) const;

    // Checks every source file in the directory and below it, and imports the ones whose cache is missing or old.
    // Only writes new cache files, so it can run on any thread while the frame thread calls ReadCache(). Only one call
    // at a time, and not during Commit(). Does nothing if the directory does not exist.
    PUniquePtr<PPreparedImports> PrepareDirectory(const PPath& Directory) const;

    // On the frame thread. Writes the .pmeta files, the records and the files extracted from the sources, and removes
    // the cache files that are no longer used. Needs another PrepareDirectory() to import the extracted files.
    PImportChanges Commit(PPreparedImports& Prepared);

    // PrepareDirectory() and Commit(), but commits each source before it prepares the next one, so that a long import
    // can be interrupted. Also imports the files that were extracted or generated, and once more the sources that got
    // default materials. Call it before PAssetRegistry::ScanDirectory(). Returns the number of imports.
    int32 ImportDirectory(const PPath& Directory);

    // The cache file of an asset. Fails if the source was not imported or the file is damaged. A damaged file is
    // deleted, so that the next import makes it again. Thread-safe. During Commit(), it can fail for an asset that is
    // imported again.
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

    struct PSourceFile
    {
        const PAssetImporter* Importer = nullptr;
        PPath Path;
    };

    // The sources that affect others come first.
    PArray<PSourceFile> FindSources(const PPath& Directory) const;
    PPreparedSource PrepareSource(const PAssetImporter& Importer, const PPath& SourceFile) const;

    bool IsUpToDate(const PAssetImporter& Importer, PPreparedSource& Source) const;

    // Runs the importer and writes the new cache files. Returns what was made, for the log.
    PResult<PString> ImportSource(const PAssetImporter& Importer, PPreparedSource& Source) const;

    // Directory is the one that was prepared.
    void
    CommitSource(const PPath& Directory, PPreparedSource& Source, PCacheUsage& Usage, PImportChanges& Changes) const;

    // Writes the generated materials, the .pmeta and the record of a source that was imported.
    PResult<void> SaveSource(const PPath& Directory, PPreparedSource& Source) const;

    // Whether the file is a source in the directory without a .pmeta, or would be one if it existed.
    bool CanSuggest(const PPath& Directory, const PPath& File) const;

    // Whether the settings suggested for the file wait until it exists.
    bool IsAwaited(const PPath& Directory, const PPath& File) const;

    // If the file has a .pmeta, only warns about the settings that differ. Does nothing if it cannot have one.
    void SaveSuggestion(const PPath& Directory, const PSettingsSuggestion& Suggestion) const;

    // Writes the file of the material if there is none, and gives the slot in Meta the material. Returns false and logs
    // a warning if it cannot, or if a texture is awaited.
    bool
    SaveMaterial(const PPath& Directory, const PPath& SourceFile, PGeneratedMaterial& Material, PAssetMeta& Meta) const;

    // For the only asset of a file in the directory. Adds the asset to the .pmeta if the file was not imported yet, so
    // that the import gives it the same GUID. The file does not have to exist.
    PResult<PAssetReference> MakeReference(const PPath& Directory, const PPath& File, PName Type) const;

    // Returns nullptr if no importer reads the file.
    const PAssetImporter* FindImporter(const PPath& File) const;

    // Adds the sources that are new or gone since the last commit of the directory.
    void CommitSourceList(const PPreparedImports& Prepared, PImportChanges& Changes);

    void RemoveOldFiles(const PCacheUsage& Usage) const;
    PResult<void> SaveRecord(const PImportRecord& Record, const PString& SourcePath) const;
    PPath GetRecordFile(const PString& SourcePath) const;

    PPath CacheDirectory;

    // Windows does not replace a file while it is open, so Commit() and ReadCache() take turns at the records.
    mutable std::mutex RecordMutex;
    PArray<PUniquePtr<PAssetImporter>> Importers;

    // The sources of each directory at its last commit.
    PMap<PString, PArray<PPath>> KnownSources;
};
