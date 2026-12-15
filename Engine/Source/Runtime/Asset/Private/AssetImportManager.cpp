#include "Asset/AssetImportManager.h"

#include "Asset/AssetLog.h"
#include "Asset/AssetMeta.h"
#include "Asset/AssetRegistry.h"
#include "Asset/TextureData.h"
#include "AssetCacheFile.h"
#include "Core/Assert.h"
#include "Core/Misc/Hash.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/PlatformTime.h"

#include <utility>

namespace
{
constexpr const char* RecordFileType = "PIMP";

// The only way to a cache file is its record, so this also covers the hashes in the cache files.
constexpr uint32 RecordVersion = 5;
constexpr int32 GuidTextLength = 36;

struct PImportedFile
{
    PString VirtualPath;
    PFileInfo Info;
    uint64 Hash = 0;
};

struct PCachedAsset
{
    PGuid Guid;
    PString Extension;
};

uint64 HashText(PStringView Text)
{
    return PHash::HashBytes(Text.GetData(), static_cast<uint64>(Text.Length()));
}

PString GetCacheFileName(const PGuid& Guid, uint64 Key, PStringView Extension)
{
    return PString::Format("{}_{:016x}{}", Guid.ToString(), Key, Extension);
}

PResult<uint64> HashFile(const PPath& File)
{
    const PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(File);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    return PHash::HashBytes(Bytes.GetValue().GetData(), static_cast<uint64>(Bytes.GetValue().Num()));
}

// Info was taken before the importer read the file.
PResult<PImportedFile> ReadImportedFile(const PPath& File, const PFileInfo& Info)
{
    const PResult<PString> VirtualPath = PPaths::ToVirtualPath(File);
    if (!VirtualPath.IsOk())
    {
        return PError{VirtualPath.GetError()};
    }
    const PResult<uint64> Hash = HashFile(File);
    if (!Hash.IsOk())
    {
        return PError{Hash.GetError()};
    }
    return PImportedFile{VirtualPath.GetValue(), Info, Hash.GetValue()};
}

// Different from the info of every file that exists if there is no file.
PFileInfo GetInfoIfExists(const PPath& File)
{
    const PResult<PFileInfo> Info = PFileSystem::GetFileInfo(File);
    return Info.IsOk() ? Info.GetValue() : PFileInfo();
}

bool HaveChanged(const PArray<PImportedFile>& Files)
{
    for (const PImportedFile& Imported : Files)
    {
        const PResult<PPath> File = PPaths::ToRealPath(Imported.VirtualPath);
        if (!File.IsOk() || GetInfoIfExists(File.GetValue()) != Imported.Info)
        {
            return true;
        }
    }
    return false;
}

uint64 ComputeKey(const PAssetImporter& Importer, const PAssetMeta& Meta, const PArray<PImportedFile>& Files)
{
    uint64 Key = HashText(Importer.GetName().ToString());
    Key = PHash::Combine(Key, static_cast<uint64>(Importer.GetVersion()));
    Key = PHash::Combine(Key, HashText(PJson::Write(Meta.Settings)));

    // A renamed source can have other names for the same GUIDs.
    for (const PAssetMetaEntry& Entry : Meta.Assets)
    {
        if (!Entry.bMissing)
        {
            Key = PHash::Combine(Key, HashText(Entry.Type.ToString()));
            Key = PHash::Combine(Key, HashText(Entry.Name));
        }
    }
    for (const PImportedFile& File : Files)
    {
        Key = PHash::Combine(Key, File.Hash);
    }
    return Key;
}

// Returns false if nothing was missing.
bool AddMissingSettings(PJsonValue& Settings, const PJsonValue& Defaults)
{
    bool bChanged = false;
    for (const PJsonMember& Default : Defaults.GetMembers())
    {
        if (!Settings.Contains(Default.Key))
        {
            Settings.Set(Default.Key, Default.Value);
            bChanged = true;
        }
    }
    return bChanged;
}

// A renamed source gives its texture or model another name. The entry keeps its GUID if it is clear which one it was.
void RenameEntry(PAssetMeta& Meta, const PArray<PImportedAsset>& Assets, const PImportedAsset& Asset)
{
    if (Meta.Find(Asset.Type, Asset.Name))
    {
        return;
    }
    for (const PImportedAsset& Other : Assets)
    {
        if (&Other != &Asset && Other.Type == Asset.Type)
        {
            return;
        }
    }

    PAssetMetaEntry* Found = nullptr;
    for (PAssetMetaEntry& Entry : Meta.Assets)
    {
        if (Entry.Type != Asset.Type || Entry.bMissing)
        {
            continue;
        }
        if (Found)
        {
            return;
        }
        Found = &Entry;
    }
    if (Found)
    {
        Found->Name = Asset.Name;
    }
}

// Marks the entries of assets that are no longer in the source, and adds the new ones. Returns false if nothing
// changed.
bool UpdateEntries(PAssetMeta& Meta, const PArray<PImportedAsset>& Assets)
{
    const PArray<PAssetMetaEntry> OldEntries = Meta.Assets;
    for (const PImportedAsset& Asset : Assets)
    {
        RenameEntry(Meta, Assets, Asset);
    }
    for (PAssetMetaEntry& Entry : Meta.Assets)
    {
        Entry.bMissing = true;
    }
    for (const PImportedAsset& Asset : Assets)
    {
        Meta.FindOrAdd(Asset.Type, Asset.Name);
    }
    return !(Meta.Assets == OldEntries);
}

int32 CountAssets(const PAssetMeta& Meta)
{
    int32 Count = 0;
    for (const PAssetMetaEntry& Entry : Meta.Assets)
    {
        Count += Entry.bMissing ? 0 : 1;
    }
    return Count;
}
}

// The last import of a source file.
struct PImportRecord
{
    uint64 Key = 0;

    // The source is the first one.
    PArray<PImportedFile> Files;
    PArray<PCachedAsset> Assets;

    // The virtual paths of the files that did not exist when settings were suggested for them. The materials that use
    // them were not generated.
    PArray<PString> AwaitedFiles;

    const PCachedAsset* Find(const PGuid& Guid) const
    {
        for (const PCachedAsset& Asset : Assets)
        {
            if (Asset.Guid == Guid)
            {
                return &Asset;
            }
        }
        return nullptr;
    }

    PResult<void> Save(const PPath& File) const
    {
        PBinaryWriter Writer = PAssetCacheFile::Begin(RecordFileType, RecordVersion);
        Writer.WriteValue(Key);
        Writer.WriteValue(static_cast<uint32>(Files.Num()));
        for (const PImportedFile& Imported : Files)
        {
            Writer.WriteText(Imported.VirtualPath);
            Writer.WriteValue(Imported.Info);
            Writer.WriteValue(Imported.Hash);
        }
        Writer.WriteValue(static_cast<uint32>(Assets.Num()));
        for (const PCachedAsset& Asset : Assets)
        {
            Writer.WriteValue(Asset.Guid);
            Writer.WriteText(Asset.Extension);
        }
        Writer.WriteValue(static_cast<uint32>(AwaitedFiles.Num()));
        for (const PString& Awaited : AwaitedFiles)
        {
            Writer.WriteText(Awaited);
        }
        const PArray<uint8> Bytes = PAssetCacheFile::Finish(std::move(Writer));
        return PFileSystem::WriteBytesAtomic(File, Bytes.GetData(), static_cast<uint64>(Bytes.Num()));
    }

    // Fails if there is no usable record of this source.
    static PResult<PImportRecord> Load(const PPath& File, PStringView SourcePath)
    {
        const PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(File);
        if (!Bytes.IsOk() || !PAssetCacheFile::HasType(Bytes.GetValue(), RecordFileType, RecordVersion) ||
            !PAssetCacheFile::IsIntact(Bytes.GetValue()))
        {
            return PError{};
        }

        PImportRecord Record;
        PBinaryReader Reader = PAssetCacheFile::ReadBody(Bytes.GetValue());
        uint32 FileCount = 0;
        if (!Reader.ReadValue(Record.Key) || !Reader.ReadValue(FileCount))
        {
            return PError{};
        }
        for (uint32 Index = 0; Index < FileCount; ++Index)
        {
            PImportedFile Imported;
            if (!Reader.ReadText(Imported.VirtualPath) || !Reader.ReadValue(Imported.Info) ||
                !Reader.ReadValue(Imported.Hash))
            {
                return PError{};
            }
            Record.Files.Add(std::move(Imported));
        }
        uint32 AssetCount = 0;
        if (!Reader.ReadValue(AssetCount))
        {
            return PError{};
        }
        for (uint32 Index = 0; Index < AssetCount; ++Index)
        {
            PCachedAsset Asset;
            if (!Reader.ReadValue(Asset.Guid) || !Reader.ReadText(Asset.Extension))
            {
                return PError{};
            }
            Record.Assets.Add(std::move(Asset));
        }
        uint32 AwaitedCount = 0;
        if (!Reader.ReadValue(AwaitedCount))
        {
            return PError{};
        }
        for (uint32 Index = 0; Index < AwaitedCount; ++Index)
        {
            PString Awaited;
            if (!Reader.ReadText(Awaited))
            {
                return PError{};
            }
            Record.AwaitedFiles.Add(std::move(Awaited));
        }

        // The name of the file is only a hash of the path.
        if (Record.Files.IsEmpty() || !(Record.Files[0].VirtualPath == SourcePath))
        {
            return PError{};
        }
        return Record;
    }
};

struct PNewFile
{
    PPath Path;
    PArray<uint8> Bytes;
};

struct PPreparedSource
{
    const PAssetImporter* Importer = nullptr;
    PPath File;
    PString VirtualPath;

    // Found by the check.
    bool bNeedsImport = false;

    // Has no files if the source was not imported before.
    PImportRecord OldRecord;

    // Only the times of the files are new.
    bool bOldRecordChanged = false;

    // The rest is for a source that was imported.
    bool bImported = false;
    PImportRecord Record;
    PAssetMeta Meta;
    PArray<PAssetMetaEntry> OldEntries;
    bool bMetaChanged = false;

    // Of the .pmeta, taken before it was read.
    PFileInfo MetaInfo;

    // Not committed yet.
    PArray<PPath> NewCacheFiles;

    // To write next to the source.
    PArray<PNewFile> NewFiles;
    PArray<PSettingsSuggestion> Suggestions;

    // Each texture has its file.
    PArray<PGeneratedMaterial> Materials;
};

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
    void AddRecord(const PImportRecord& Record)
    {
        for (const PCachedAsset& Asset : Record.Assets)
        {
            Files.FindOrAdd(Asset.Guid).InUse.Add(GetCacheFileName(Asset.Guid, Record.Key, Asset.Extension));
            AddExtension(Asset.Extension);
        }
    }

    void AddExtension(const PString& Extension)
    {
        if (!Extensions.Contains(Extension))
        {
            Extensions.Add(Extension);
        }
    }

    PMap<PGuid, PGuidFiles> Files;

    // Of the files that can be old.
    PArray<PString> Extensions;
};

PPreparedImports::PPreparedImports() : Usage(PUniquePtr<PCacheUsage>::Make())
{
}

PPreparedImports::~PPreparedImports()
{
    for (const PPreparedSource& Source : Sources)
    {
        for (const PPath& File : Source.NewCacheFiles)
        {
            PFileSystem::Remove(File);
        }
    }
}

namespace
{
// Whether Name is BaseName alone or with a number behind it.
bool IsNumberedName(PStringView Name, PStringView BaseName)
{
    const int32 SuffixLength = Name.Length() - BaseName.Length();
    if (SuffixLength < 0 || !Name.LeftChop(SuffixLength).EqualsIgnoreCase(BaseName))
    {
        return false;
    }
    for (const char Character : Name.RightChop(BaseName.Length()))
    {
        if (Character < '0' || Character > '9')
        {
            return false;
        }
    }
    return true;
}

PString ToText(const PJsonValue& Value)
{
    const PString Text = PJson::Write(Value);

    // Without the line break at the end.
    return PString(PStringView(Text).LeftChop(1));
}

bool HasBytes(const PPath& File, const PArray<uint8>& Bytes)
{
    if (GetInfoIfExists(File).Size != static_cast<uint64>(Bytes.Num()))
    {
        return false;
    }
    const PResult<PArray<uint8>> Read = PFileSystem::ReadBytes(File);
    return Read.IsOk() && Read.GetValue() == Bytes;
}

bool IsInDirectory(const PPath& Directory, const PPath& File)
{
    return PStringView(File.ToString()).StartsWith(Directory.ToString() + "/");
}

PResult<void> WriteNewFiles(const PArray<PNewFile>& Files)
{
    for (const PNewFile& File : Files)
    {
        const PResult<void> Written = PFileSystem::WriteBytesAtomic(
            File.Path, File.Bytes.GetData(), static_cast<uint64>(File.Bytes.Num()), false);
        if (!Written.IsOk())
        {
            return Written;
        }
        PE_LOG(LogAsset, Info, "Extracted {}", File.Path);
    }
    return {};
}

// Warns about the settings in the .pmeta that are not the suggested ones.
void ReportDifferences(const PAssetImporter& Importer, const PSettingsSuggestion& Suggestion)
{
    PResult<PAssetMeta> Meta = PAssetMeta::Load(PAssetMeta::GetMetaFile(Suggestion.File));
    if (!Meta.IsOk())
    {
        // The import of the file logs the error.
        return;
    }
    PJsonValue& Settings = Meta.GetValue().Settings;
    AddMissingSettings(Settings, Importer.MakeDefaultSettings(Suggestion.File));
    for (const PJsonMember& Suggested : Suggestion.Settings.GetMembers())
    {
        const PString Current = ToText(Settings[Suggested.Key]);
        const PString Expected = ToText(Suggested.Value);
        if (!(Current == Expected))
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}: \"{}\" is {}, but the materials that use the file need {}",
                Suggestion.File,
                Suggested.Key,
                Current,
                Expected);
        }
    }
}

// Finds a name for the files that importers extract from one source.
class PExtractedFilePlacer
{
public:
    PExtractedFilePlacer(const PPath& InDirectory, PArray<PNewFile>& InNewFiles)
        : Directory(InDirectory),
          NewFiles(InNewFiles)
    {
    }

    // Returns the file that already has the bytes, or adds a new file with a name that is free.
    PPath Place(PExtractedFile& Extracted)
    {
        for (const PPath& File : GetFiles(Extracted.Extension))
        {
            if (IsNumberedName(File.GetStem(), Extracted.BaseName) && HasBytes(File, Extracted.Bytes))
            {
                return File;
            }
        }
        for (const PNewFile& File : NewFiles)
        {
            if (IsNumberedName(File.Path.GetStem(), Extracted.BaseName) &&
                File.Path.GetExtension() == Extracted.Extension && File.Bytes == Extracted.Bytes)
            {
                return File.Path;
            }
        }

        PPath Path = Directory / PPath(Extracted.BaseName + Extracted.Extension);
        for (int32 Number = 1; PFileSystem::Exists(Path) || IsTaken(Path); ++Number)
        {
            Path = Directory / PPath(PString::Format("{}{}{}", Extracted.BaseName, Number, Extracted.Extension));
        }
        NewFiles.Add({Path, std::move(Extracted.Bytes)});
        return Path;
    }

private:
    const PArray<PPath>& GetFiles(const PString& Extension)
    {
        if (!FilesByExtension.Contains(Extension))
        {
            PArray<PPath> Files;
            for (const PPath& File : PFileSystem::FindFiles(Directory, Extension))
            {
                if (File.GetParent() == Directory)
                {
                    Files.Add(File);
                }
            }
            FilesByExtension.Add(Extension, std::move(Files));
        }
        return *FilesByExtension.Find(Extension);
    }

    bool IsTaken(const PPath& Path) const
    {
        for (const PNewFile& File : NewFiles)
        {
            if (PStringView(File.Path.ToString()).EqualsIgnoreCase(Path.ToString()))
            {
                return true;
            }
        }
        return false;
    }

    PPath Directory;
    PArray<PNewFile>& NewFiles;

    // The files in the directory for each extension that was asked for.
    PMap<PString, PArray<PPath>> FilesByExtension;
};
}

PAssetImportManager::PAssetImportManager(const PPath& InCacheDirectory) : CacheDirectory(InCacheDirectory)
{
}

void PAssetImportManager::RegisterImporter(PUniquePtr<PAssetImporter> Importer)
{
    PE_ASSERT(Importer.IsValid());
    Importers.Add(std::move(Importer));
}

bool PAssetImportManager::CanImport(const PPath& File) const
{
    return FindImporter(File) != nullptr;
}

PUniquePtr<PPreparedImports> PAssetImportManager::CheckDirectory(const PPath& Directory) const
{
    PUniquePtr<PPreparedImports> Prepared = PUniquePtr<PPreparedImports>::Make();
    Prepared->Directory = Directory;
    for (const PSourceFile& Source : FindSources(Directory))
    {
        const PPreparedSource& Checked = Prepared->Sources.Emplace(CheckSource(*Source.Importer, Source.Path));
        Prepared->ImportCount += Checked.bNeedsImport ? 1 : 0;
    }
    return Prepared;
}

bool PAssetImportManager::PrepareNext(PPreparedImports& Prepared, const std::atomic<bool>& bStop) const
{
    while (Prepared.NextSource < Prepared.Sources.Num() && !bStop)
    {
        PPreparedSource& Source = Prepared.Sources[Prepared.NextSource];
        if (Source.bNeedsImport)
        {
            // A commit can have written its .pmeta, and it can be gone. The next check commits that.
            Source = CheckSource(*Source.Importer, Source.File);
            Source.bNeedsImport = Source.bNeedsImport && PFileSystem::Exists(Source.File);
            Prepared.ImportCount -= Source.bNeedsImport ? 0 : 1;
        }
        if (!Source.bNeedsImport)
        {
            ++Prepared.NextSource;
            continue;
        }
        ImportCheckedSource(Source, bStop);
        if (bStop)
        {
            return false;
        }
        ++Prepared.NextSource;
        ++Prepared.PreparedCount;
        return true;
    }
    return false;
}

const PPath* PAssetImportManager::FindNextImport(const PPreparedImports& Prepared) const
{
    for (int32 Index = Prepared.NextSource; Index < Prepared.Sources.Num(); ++Index)
    {
        if (Prepared.Sources[Index].bNeedsImport)
        {
            return &Prepared.Sources[Index].File;
        }
    }
    return nullptr;
}

PImportChanges PAssetImportManager::Commit(PPreparedImports& Prepared)
{
    PImportChanges Changes;

    // First, so that a source that was moved or copied does not meet the old one, and so that the sources that are
    // imported later are registered already. Their cache can be missing until then.
    if (!std::exchange(Prepared.bSourceListCommitted, true))
    {
        CommitSourceList(Prepared, Changes);
    }
    for (; Prepared.CommittedSources < Prepared.NextSource; ++Prepared.CommittedSources)
    {
        CommitSource(Prepared.Directory, Prepared.Sources[Prepared.CommittedSources], *Prepared.Usage, Changes);
    }
    Prepared.CommittedImports += Changes.ImportedSources;
    if (Prepared.CommittedSources == Prepared.Sources.Num() && Prepared.CommittedImports > 0)
    {
        RemoveOldFiles(*Prepared.Usage);
        Prepared.CommittedImports = 0;
    }
    return Changes;
}

void PAssetImportManager::RemoveOldFiles(PPreparedImports& Prepared) const
{
    if (Prepared.CommittedImports == 0)
    {
        return;
    }
    for (int32 Index = Prepared.CommittedSources; Index < Prepared.Sources.Num(); ++Index)
    {
        Prepared.Usage->AddRecord(Prepared.Sources[Index].OldRecord);
    }
    RemoveOldFiles(*Prepared.Usage);
    Prepared.CommittedImports = 0;
}

int32 PAssetImportManager::ImportDirectory(const PPath& Directory)
{
    PPreparedImports Prepared;
    Prepared.Directory = Directory;
    PImportChanges Changes;
    PCacheUsage Usage;
    for (const bool bAffectsOthers : {true, false})
    {
        // The second time also finds the files that were extracted.
        for (const PSourceFile& Source : FindSources(Directory))
        {
            if (Source.Importer->AffectsOtherSources() == bAffectsOthers)
            {
                PPreparedSource& PreparedSource = Prepared.Sources.Emplace(
                    PrepareSource(*Source.Importer, Source.Path));
                if (!PreparedSource.Materials.IsEmpty())
                {
                    // The default materials of its meshes are in the settings only after the commit. The cache files of
                    // this import are old after the next one.
                    PCacheUsage OldUsage;
                    CommitSource(Directory, PreparedSource, OldUsage, Changes);
                    PreparedSource = PrepareSource(*Source.Importer, Source.Path);
                }
                CommitSource(Directory, PreparedSource, Usage, Changes);
            }
        }
    }
    CommitSourceList(Prepared, Changes);
    if (Changes.ImportedSources > 0)
    {
        RemoveOldFiles(Usage);
    }
    return Changes.ImportedSources;
}

PResult<PArray<uint8>> PAssetImportManager::ReadCache(const PAssetInfo& Asset) const
{
    const PResult<PImportRecord> Record = [this, &Asset]()
    {
        const std::scoped_lock Lock(RecordMutex);
        return PImportRecord::Load(GetRecordFile(Asset.SourcePath), Asset.SourcePath);
    }();
    const PCachedAsset* Cached = Record.IsOk() ? Record.GetValue().Find(Asset.Guid) : nullptr;
    if (!Cached)
    {
        return PError{PString::Format("{} was not imported", Asset.VirtualPath)};
    }

    const PPath File = CacheDirectory / PPath(GetCacheFileName(Asset.Guid, Record.GetValue().Key, Cached->Extension));
    PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(File);
    if (Bytes.IsOk() && !PAssetCacheFile::IsIntact(Bytes.GetValue()))
    {
        PFileSystem::Remove(File);
        return PError{PString::Format("The cache file of {} was damaged: {}", Asset.VirtualPath, File)};
    }
    return Bytes;
}

uint64 PAssetImportManager::FindImportKey(const PAssetInfo& Asset) const
{
    if (Asset.SourcePath.IsEmpty())
    {
        return 0;
    }
    const std::scoped_lock Lock(RecordMutex);
    if (const uint64* Key = ImportKeys.Find(Asset.SourcePath))
    {
        return *Key;
    }
    const PResult<PImportRecord> Record = PImportRecord::Load(GetRecordFile(Asset.SourcePath), Asset.SourcePath);
    const uint64 Key = Record.IsOk() ? Record.GetValue().Key : 0;
    ImportKeys.FindOrAdd(Asset.SourcePath) = Key;
    return Key;
}

PArray<PAssetImportManager::PSourceFile> PAssetImportManager::FindSources(const PPath& Directory) const
{
    PArray<PSourceFile> Sources;
    for (const bool bAffectsOthers : {true, false})
    {
        for (const PUniquePtr<PAssetImporter>& Importer : Importers)
        {
            if (Importer->AffectsOtherSources() != bAffectsOthers)
            {
                continue;
            }
            for (const PString& Extension : Importer->GetExtensions())
            {
                for (const PPath& File : PFileSystem::FindFiles(Directory, Extension))
                {
                    Sources.Add({Importer.Get(), File});
                }
            }
        }
    }
    return Sources;
}

PPreparedSource PAssetImportManager::CheckSource(const PAssetImporter& Importer, const PPath& SourceFile) const
{
    PPreparedSource Source;
    Source.Importer = &Importer;
    Source.File = SourceFile;
    const PResult<PString> VirtualPath = PPaths::ToVirtualPath(SourceFile);
    if (!VirtualPath.IsOk())
    {
        PE_LOG(LogAsset, Error, "{}", VirtualPath.GetError());
        return Source;
    }
    Source.VirtualPath = VirtualPath.GetValue();
    PResult<PImportRecord> OldRecord = PImportRecord::Load(GetRecordFile(Source.VirtualPath), Source.VirtualPath);
    if (OldRecord.IsOk())
    {
        Source.OldRecord = std::move(OldRecord.GetValue());
    }

    const PPath MetaFile = PAssetMeta::GetMetaFile(SourceFile);
    Source.MetaInfo = GetInfoIfExists(MetaFile);
    if (PFileSystem::Exists(MetaFile))
    {
        PResult<PAssetMeta> Loaded = PAssetMeta::Load(MetaFile);
        if (!Loaded.IsOk())
        {
            // Replacing it would lose the GUIDs.
            PE_LOG(LogAsset, Error, "Failed to import {}: {}", Source.VirtualPath, Loaded.GetError());
            return Source;
        }
        Source.Meta = std::move(Loaded.GetValue());
        if (IsUpToDate(Importer, Source))
        {
            return Source;
        }
    }
    else
    {
        Source.bMetaChanged = true;
    }
    Source.bNeedsImport = true;
    return Source;
}

void PAssetImportManager::ImportCheckedSource(PPreparedSource& Source, const std::atomic<bool>& bStop) const
{
    const double StartSeconds = PPlatformTime::GetSeconds();
    const PResult<PString> Imported = ImportSource(Source, bStop);
    if (bStop)
    {
        PE_LOG(LogAsset, Info, "Stopped the import of {}", Source.VirtualPath);
        return;
    }
    if (!Imported.IsOk())
    {
        PE_LOG(LogAsset, Error, "Failed to import {}: {}", Source.VirtualPath, Imported.GetError());
        return;
    }
    if (HaveChanged(Source.Record.Files))
    {
        PE_LOG(LogAsset, Info, "{} changed while it was imported. Dropped the result", Source.VirtualPath);
        return;
    }
    Source.bImported = true;
    const double Milliseconds = (PPlatformTime::GetSeconds() - StartSeconds) * 1000.0;
    PE_LOG(LogAsset, Info, "Imported {}: {}, {:.1f} ms", Source.VirtualPath, Imported.GetValue(), Milliseconds);
}

PPreparedSource PAssetImportManager::PrepareSource(const PAssetImporter& Importer, const PPath& SourceFile) const
{
    static const std::atomic<bool> bNeverStop = false;
    PPreparedSource Source = CheckSource(Importer, SourceFile);
    if (Source.bNeedsImport)
    {
        ImportCheckedSource(Source, bNeverStop);
    }
    return Source;
}

bool PAssetImportManager::IsUpToDate(const PAssetImporter& Importer, PPreparedSource& Source) const
{
    PImportRecord& Record = Source.OldRecord;
    const PAssetMeta& Meta = Source.Meta;
    if (Record.Files.IsEmpty())
    {
        return false;
    }
    for (PImportedFile& Imported : Record.Files)
    {
        const PResult<PPath> File = PPaths::ToRealPath(Imported.VirtualPath);
        if (!File.IsOk())
        {
            return false;
        }
        const PResult<PFileInfo> Info = PFileSystem::GetFileInfo(File.GetValue());
        if (!Info.IsOk())
        {
            return false;
        }
        if (Info.GetValue() == Imported.Info)
        {
            continue;
        }
        const PResult<uint64> Hash = HashFile(File.GetValue());
        if (!Hash.IsOk() || Hash.GetValue() != Imported.Hash)
        {
            return false;
        }

        // Otherwise every check would read the files again.
        Imported.Info = Info.GetValue();
        Source.bOldRecordChanged = true;
    }

    // Importing again suggests the settings and generates the materials.
    for (const PString& Awaited : Record.AwaitedFiles)
    {
        const PResult<PPath> File = PPaths::ToRealPath(Awaited);
        if (File.IsOk() && PFileSystem::Exists(File.GetValue()))
        {
            return false;
        }
    }

    if (!(Meta.Importer == Importer.GetName()) || Record.Key != ComputeKey(Importer, Meta, Record.Files) ||
        CountAssets(Meta) != Record.Assets.Num())
    {
        return false;
    }
    for (const PAssetMetaEntry& Entry : Meta.Assets)
    {
        if (Entry.bMissing)
        {
            continue;
        }
        const PCachedAsset* Cached = Record.Find(Entry.Guid);
        if (!Cached)
        {
            return false;
        }
        const PPath File = CacheDirectory / PPath(GetCacheFileName(Entry.Guid, Record.Key, Cached->Extension));
        if (!PFileSystem::Exists(File))
        {
            return false;
        }
    }
    return true;
}

PResult<PString> PAssetImportManager::ImportSource(PPreparedSource& Source, const std::atomic<bool>& bStop) const
{
    const PAssetImporter& Importer = *Source.Importer;
    const PResult<PFileInfo> Info = PFileSystem::GetFileInfo(Source.File);
    if (!Info.IsOk())
    {
        return PError{Info.GetError()};
    }

    PAssetMeta& Meta = Source.Meta;
    PImportRecord& Record = Source.Record;
    Source.OldEntries = Meta.Assets;
    if (AddMissingSettings(Meta.Settings, Importer.MakeDefaultSettings(Source.File)))
    {
        Source.bMetaChanged = true;
    }
    PResult<PImportResult> Result = Importer.Import(Source.File, Meta.Settings, bStop);
    if (!Result.IsOk())
    {
        return PError{Result.GetError()};
    }

    PArray<PImportDependency> Files = {{Source.File, Info.GetValue()}};
    Files.Append(Result.GetValue().Dependencies);
    for (const PImportDependency& File : Files)
    {
        PResult<PImportedFile> Imported = ReadImportedFile(File.Path, File.Info);
        if (!Imported.IsOk())
        {
            return PError{Imported.GetError()};
        }
        Record.Files.Add(std::move(Imported.GetValue()));
    }

    const PArray<PImportedAsset>& Assets = Result.GetValue().Assets;
    if (UpdateEntries(Meta, Assets) || !(Meta.Importer == Importer.GetName()))
    {
        Meta.Importer = Importer.GetName();
        Source.bMetaChanged = true;
    }
    Record.Key = ComputeKey(Importer, Meta, Record.Files);
    for (const PImportedAsset& Asset : Assets)
    {
        const PGuid Guid = Meta.Find(Asset.Type, Asset.Name)->Guid;
        const PPath File = CacheDirectory / PPath(GetCacheFileName(Guid, Record.Key, Asset.CacheExtension));

        // The same name means the same bytes, and the frame thread may be reading the file.
        if (!PFileSystem::Exists(File))
        {
            const PResult<void> Written = PFileSystem::WriteBytesAtomic(
                File, Asset.Bytes.GetData(), static_cast<uint64>(Asset.Bytes.Num()));
            if (!Written.IsOk())
            {
                return PError{Written.GetError()};
            }
            Source.NewCacheFiles.Add(File);
        }
        Record.Assets.Add(PCachedAsset{Guid, Asset.CacheExtension});
    }

    PExtractedFilePlacer Placer(Source.File.GetParent(), Source.NewFiles);
    PArray<PPath> PlacedFiles;
    for (PExtractedFile& Extracted : Result.GetValue().ExtractedFiles)
    {
        const PPath File = Placer.Place(Extracted);
        if (!Extracted.SuggestedSettings.IsNull())
        {
            Source.Suggestions.Add({File, std::move(Extracted.SuggestedSettings)});
        }
        PlacedFiles.Add(File);
    }
    Source.Materials = std::move(Result.GetValue().Materials);
    for (PGeneratedMaterial& Material : Source.Materials)
    {
        for (PGeneratedTexture& Texture : Material.Textures)
        {
            if (Texture.ExtractedFile != IndexNone)
            {
                Texture.File = PlacedFiles[Texture.ExtractedFile];
            }
        }
    }
    Source.Suggestions.Append(Result.GetValue().Suggestions);

    const PString& Summary = Result.GetValue().Summary;
    return Summary.IsEmpty() ? PString::Format("{} assets", Assets.Num()) : Summary;
}

void PAssetImportManager::CommitSource(
    const PPath& Directory, PPreparedSource& Source, PCacheUsage& Usage, PImportChanges& Changes) const
{
    const PPath MetaFile = PAssetMeta::GetMetaFile(Source.File);
    if (Source.bImported && GetInfoIfExists(MetaFile) != Source.MetaInfo)
    {
        // Saving it would undo the edit.
        PE_LOG(LogAsset, Info, "{} changed while it was imported. Dropped the result", MetaFile);
        Source.bImported = false;
    }
    for (const PNewFile& File : Source.NewFiles)
    {
        if (Source.bImported && PFileSystem::Exists(File.Path))
        {
            PE_LOG(LogAsset, Info, "{} appeared during the import of {}. Dropped the result", File.Path, Source.File);
            Source.bImported = false;
        }
    }
    if (Source.bImported)
    {
        PResult<void> Saved = WriteNewFiles(Source.NewFiles);

        // Also after a failure, because the next import of the files that were written would use the default settings.
        for (const PSettingsSuggestion& Suggestion : Source.Suggestions)
        {
            SaveSuggestion(Directory, Suggestion);
        }
        if (Saved.IsOk())
        {
            Saved = SaveSource(Directory, Source);
        }
        if (!Saved.IsOk())
        {
            PE_LOG(LogAsset, Error, "Failed to import {}: {}", Source.VirtualPath, Saved.GetError());
            Source.bImported = false;
        }
    }
    if (!Source.bImported)
    {
        Usage.AddRecord(Source.OldRecord);
        if (Source.bOldRecordChanged)
        {
            const PResult<void> Saved = SaveRecord(Source.OldRecord, Source.VirtualPath);
            if (!Saved.IsOk())
            {
                PE_LOG(LogAsset, Warning, "{}", Saved.GetError());
            }
        }
        return;
    }

    Source.NewCacheFiles.Clear();
    Source.NewFiles.Clear();
    ++Changes.ImportedSources;
    if (!Changes.ChangedMetaFiles.Contains(MetaFile))
    {
        Changes.ChangedMetaFiles.Add(MetaFile);
    }
    for (const PCachedAsset& Asset : Source.Record.Assets)
    {
        Changes.Assets.Add(Asset.Guid);
    }

    Usage.AddRecord(Source.Record);
    for (const PCachedAsset& Asset : Source.OldRecord.Assets)
    {
        Usage.AddExtension(Asset.Extension);
        if (!Source.Record.Find(Asset.Guid))
        {
            Changes.Assets.Add(Asset.Guid);
        }
    }
    for (const PAssetMetaEntry& Entry : Source.OldEntries)
    {
        Usage.Files.FindOrAdd(Entry.Guid).bImported = true;
    }
    for (const PAssetMetaEntry& Entry : Source.Meta.Assets)
    {
        Usage.Files.FindOrAdd(Entry.Guid).bImported = true;
    }
}

PResult<void> PAssetImportManager::SaveSource(const PPath& Directory, PPreparedSource& Source) const
{
    for (PGeneratedMaterial& Material : Source.Materials)
    {
        // The settings are not the ones of this import any more, so the next check imports the source again.
        Source.bMetaChanged |= SaveMaterial(Directory, Source.File, Material, Source.Meta);
    }
    if (Source.bMetaChanged)
    {
        const PResult<void> Saved = Source.Meta.Save(PAssetMeta::GetMetaFile(Source.File));
        if (!Saved.IsOk())
        {
            return Saved;
        }
    }
    for (const PSettingsSuggestion& Suggestion : Source.Suggestions)
    {
        if (IsAwaited(Directory, Suggestion.File))
        {
            const PResult<PString> VirtualPath = PPaths::ToVirtualPath(Suggestion.File);
            if (VirtualPath.IsOk())
            {
                Source.Record.AwaitedFiles.Add(VirtualPath.GetValue());
            }
        }
    }
    return SaveRecord(Source.Record, Source.VirtualPath);
}

bool PAssetImportManager::CanSuggest(const PPath& Directory, const PPath& File) const
{
    return FindImporter(File) && IsInDirectory(Directory, File) && !PFileSystem::Exists(PAssetMeta::GetMetaFile(File));
}

bool PAssetImportManager::IsAwaited(const PPath& Directory, const PPath& File) const
{
    return CanSuggest(Directory, File) && !PFileSystem::Exists(File);
}

void PAssetImportManager::SaveSuggestion(const PPath& Directory, const PSettingsSuggestion& Suggestion) const
{
    const PAssetImporter* Importer = FindImporter(Suggestion.File);
    if (!Importer || !IsInDirectory(Directory, Suggestion.File))
    {
        return;
    }
    if (!CanSuggest(Directory, Suggestion.File))
    {
        ReportDifferences(*Importer, Suggestion);
        return;
    }
    if (!PFileSystem::Exists(Suggestion.File))
    {
        PE_LOG(
            LogAsset, Warning, "{} does not exist, so the settings suggested for it were not saved", Suggestion.File);
        return;
    }

    PAssetMeta Meta;
    Meta.Importer = Importer->GetName();
    Meta.Settings = Suggestion.Settings;
    AddMissingSettings(Meta.Settings, Importer->MakeDefaultSettings(Suggestion.File));
    const PResult<void> Saved = Meta.Save(PAssetMeta::GetMetaFile(Suggestion.File));
    if (!Saved.IsOk())
    {
        PE_LOG(LogAsset, Warning, "{}", Saved.GetError());
    }
}

bool PAssetImportManager::SaveMaterial(
    const PPath& Directory, const PPath& SourceFile, PGeneratedMaterial& Material, PAssetMeta& Meta) const
{
    const PPath File = SourceFile.GetParent() / PPath(Material.BaseName + PMaterialData::FileExtension);
    if (!FindImporter(File))
    {
        return false;
    }
    for (const PGeneratedTexture& Texture : Material.Textures)
    {
        if (IsAwaited(Directory, Texture.File))
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}: The material {} is not generated until {} exists",
                SourceFile,
                Material.Slot,
                Texture.File);
            return false;
        }
    }

    if (!PFileSystem::Exists(File))
    {
        for (const PGeneratedTexture& Texture : Material.Textures)
        {
            PResult<PAssetReference> Reference = MakeReference(Directory, Texture.File, PTextureData::TypeName);
            if (!Reference.IsOk())
            {
                PE_LOG(LogAsset, Warning, "{}: Left out {}: {}", File, Texture.Name, Reference.GetError());
                continue;
            }
            Material.Data.Values.Add({Texture.Name, {}, std::move(Reference.GetValue())});
        }
        const PString Text = PJson::Write(Material.Data.ToJson());
        const PResult<void> Written = PFileSystem::WriteBytesAtomic(
            File, Text.CStr(), static_cast<uint64>(Text.Length()), false);
        if (!Written.IsOk())
        {
            PE_LOG(LogAsset, Warning, "{}", Written.GetError());
            return false;
        }
        PE_LOG(LogAsset, Info, "Generated {}", File);
    }

    const PResult<PAssetReference> Reference = MakeReference(Directory, File, PMaterialData::TypeName);
    if (!Reference.IsOk())
    {
        PE_LOG(
            LogAsset, Warning, "{}: The slot {} has no material: {}", SourceFile, Material.Slot, Reference.GetError());
        return false;
    }
    PJsonValue Materials = Meta.Settings[PGeneratedMaterial::SettingsKey];
    Materials.Set(Material.Slot, Reference.GetValue().ToJson());
    Meta.Settings.Set(PGeneratedMaterial::SettingsKey, std::move(Materials));
    return true;
}

PResult<PAssetReference> PAssetImportManager::MakeReference(const PPath& Directory, const PPath& File, PName Type) const
{
    const PAssetImporter* Importer = FindImporter(File);
    if (!Importer || !(Importer->GetSingleAssetType() == Type) || !IsInDirectory(Directory, File))
    {
        return PError{PString::Format("{} cannot be imported as a {}", File, Type)};
    }
    const PResult<PString> SourcePath = PPaths::ToVirtualPath(File);
    if (!SourcePath.IsOk())
    {
        return PError{SourcePath.GetError()};
    }

    PAssetMeta Meta;
    const PPath MetaFile = PAssetMeta::GetMetaFile(File);
    if (PFileSystem::Exists(MetaFile))
    {
        PResult<PAssetMeta> Loaded = PAssetMeta::Load(MetaFile);
        if (!Loaded.IsOk())
        {
            return PError{Loaded.GetError()};
        }
        Meta = std::move(Loaded.GetValue());
    }
    else
    {
        Meta.Importer = Importer->GetName();
        Meta.Settings = Importer->MakeDefaultSettings(File);
    }

    const PString Name = File.GetStem();
    const PString VirtualPath = PAssetRegistry::MakeVirtualPath(SourcePath.GetValue(), Type, Name);
    for (const PAssetMetaEntry& Entry : Meta.Assets)
    {
        // It has another name if the file was renamed since the last import.
        if (Entry.Type == Type && !Entry.bMissing)
        {
            return PAssetReference{Entry.Guid, VirtualPath};
        }
    }
    const PGuid Guid = Meta.FindOrAdd(Type, Name).Guid;
    const PResult<void> Saved = Meta.Save(MetaFile);
    if (!Saved.IsOk())
    {
        return PError{Saved.GetError()};
    }
    return PAssetReference{Guid, VirtualPath};
}

const PAssetImporter* PAssetImportManager::FindImporter(const PPath& File) const
{
    const PString FileExtension = File.GetExtension();
    for (const PUniquePtr<PAssetImporter>& Importer : Importers)
    {
        for (const PString& Extension : Importer->GetExtensions())
        {
            if (PStringView(FileExtension).EqualsIgnoreCase(Extension))
            {
                return Importer.Get();
            }
        }
    }
    return nullptr;
}

void PAssetImportManager::CommitSourceList(const PPreparedImports& Prepared, PImportChanges& Changes)
{
    PArray<PPath> Sources;
    for (const PPreparedSource& Source : Prepared.Sources)
    {
        Sources.Add(Source.File);
    }
    PArray<PPath>& Known = KnownSources.FindOrAdd(Prepared.Directory.ToString());
    if (Sources == Known)
    {
        return;
    }

    for (const PPath& File : Known)
    {
        const PResult<PString> VirtualPath = PPaths::ToVirtualPath(File);
        if (Sources.Contains(File) || !VirtualPath.IsOk())
        {
            continue;
        }
        Changes.RemovedMetaFiles.Add(PAssetMeta::GetMetaFile(File));
        const PString& Path = VirtualPath.GetValue();
        const PResult<PImportRecord> Record = PImportRecord::Load(GetRecordFile(Path), Path);
        if (Record.IsOk())
        {
            for (const PCachedAsset& Asset : Record.GetValue().Assets)
            {
                Changes.Assets.Add(Asset.Guid);
            }
        }
    }
    for (const PPath& File : Sources)
    {
        if (!Known.Contains(File))
        {
            Changes.ChangedMetaFiles.Add(PAssetMeta::GetMetaFile(File));
        }
    }
    Known = std::move(Sources);
}

void PAssetImportManager::RemoveOldFiles(const PCacheUsage& Usage) const
{
    for (const PString& Extension : Usage.Extensions)
    {
        for (const PPath& File : PFileSystem::FindFiles(CacheDirectory, Extension))
        {
            const PString Name = File.GetFileName();
            if (Name.Length() <= GuidTextLength)
            {
                continue;
            }
            const PResult<PGuid> Guid = PGuid::Parse(PStringView(Name).LeftChop(Name.Length() - GuidTextLength));
            const PGuidFiles* Files = Guid.IsOk() ? Usage.Files.Find(Guid.GetValue()) : nullptr;
            if (Files && Files->bImported && !Files->InUse.Contains(Name))
            {
                PFileSystem::Remove(File);
            }
        }
    }
}

PResult<void> PAssetImportManager::SaveRecord(const PImportRecord& Record, const PString& SourcePath) const
{
    const std::scoped_lock Lock(RecordMutex);
    PResult<void> Saved = Record.Save(GetRecordFile(SourcePath));
    ImportKeys.Remove(SourcePath);
    return Saved;
}

PPath PAssetImportManager::GetRecordFile(const PString& SourcePath) const
{
    return CacheDirectory / PPath(PString::Format("{:016x}.pimport", HashText(SourcePath)));
}
