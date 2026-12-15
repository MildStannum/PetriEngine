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

#include <atomic>
#include <mutex>

struct PAssetInfo;
struct PAssetMeta;
struct PAssetReference;
struct PCacheUsage;
struct PGeneratedMaterial;
struct PImportRecord;
struct PPreparedSource;

// What PAssetImportManager::CheckDirectory() found and PrepareNext() made. Opaque outside the manager.
struct PPreparedImports
{
    PPreparedImports();

    // Removes the new cache files that were not committed.
    ~PPreparedImports();

    PPreparedImports(const PPreparedImports&) = delete;
    PPreparedImports& operator=(const PPreparedImports&) = delete;

    PPath Directory;

    // Every source in the directory, also the ones that are up to date.
    PArray<PPreparedSource> Sources;

    // The sources that need an import, and the ones of them that PrepareNext() imported or failed to import.
    int32 ImportCount = 0;
    int32 PreparedCount = 0;

    // The sources before NextSource were prepared, and the ones before CommittedSources were committed.
    int32 NextSource = 0;
    int32 CommittedSources = 0;
    bool bSourceListCommitted = false;
    int32 CommittedImports = 0;
    PUniquePtr<PCacheUsage> Usage;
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

    // Finds every source file in the directory and below it, and checks which ones have a missing or old cache. The
    // sources that affect others come first. Finds none if the directory does not exist.
    // CheckDirectory() and PrepareNext() only write new cache files, so they can run on any thread while the frame
    // thread calls ReadCache(). Only one call at a time, and not during Commit().
    PUniquePtr<PPreparedImports> CheckDirectory(const PPath& Directory) const;

    // Imports the next source that needs it. Checks it again first, as a commit can have changed its .pmeta. Returns
    // false if none is left, or if bStop was set: then an import that runs stops soon.
    bool PrepareNext(PPreparedImports& Prepared, const std::atomic<bool>& bStop) const;

    // The source that PrepareNext() imports next. nullptr if none is left.
    const PPath* FindNextImport(const PPreparedImports& Prepared) const;

    // On the frame thread. Writes the .pmeta files, the records and the files extracted from the sources that were
    // prepared since the last call. Once PrepareNext() returned false without bStop, removes the cache files that are
    // no longer used. Needs another check to import the extracted files.
    PImportChanges Commit(PPreparedImports& Prepared);

    // On the frame thread, for imports that stopped before every source was committed. Removes the cache files that
    // the committed sources no longer use.
    void RemoveOldFiles(PPreparedImports& Prepared) const;

    // Checks, prepares and commits each source before it prepares the next one. Also imports the files that were
    // extracted or generated, and once more the sources that got default materials. Call it before
    // PAssetRegistry::ScanDirectory(). Returns the number of imports.
    int32 ImportDirectory(const PPath& Directory);

    // The cache file of an asset. Fails if the source was not imported or the file is damaged. A damaged file is
    // deleted, so that the next import makes it again. Thread-safe. During Commit(), it can fail for an asset that is
    // imported again.
    PResult<PArray<uint8>> ReadCache(const PAssetInfo& Asset) const;

    // The key of the last import of the source of the asset, which names its cache files. Another one after each
    // import, and the same between runs. 0 if the source was not imported, or for an asset made by code.
    uint64 FindImportKey(const PAssetInfo& Asset) const;

private:
    struct PSourceFile
    {
        const PAssetImporter* Importer = nullptr;
        PPath Path;
    };

    // The sources that affect others come first.
    PArray<PSourceFile> FindSources(const PPath& Directory) const;
    // Finds whether the source needs an import.
    PPreparedSource CheckSource(const PAssetImporter& Importer, const PPath& SourceFile) const;

    // Imports a source that CheckSource() found to need it.
    void ImportCheckedSource(PPreparedSource& Source, const std::atomic<bool>& bStop) const;

    // CheckSource() and ImportCheckedSource().
    PPreparedSource PrepareSource(const PAssetImporter& Importer, const PPath& SourceFile) const;

    bool IsUpToDate(const PAssetImporter& Importer, PPreparedSource& Source) const;

    // Runs the importer and writes the new cache files. Returns what was made, for the log.
    PResult<PString> ImportSource(PPreparedSource& Source, const std::atomic<bool>& bStop) const;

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
    // Also guards ImportKeys.
    mutable std::mutex RecordMutex;

    // By the virtual path of the source. Filled as the keys are looked for, and kept up to date as records are saved.
    mutable PMap<PString, uint64> ImportKeys;
    PArray<PUniquePtr<PAssetImporter>> Importers;

    // The sources of each directory at its last commit.
    PMap<PString, PArray<PPath>> KnownSources;
};
