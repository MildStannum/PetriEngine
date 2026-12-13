#include "Asset/AssetImportManager.h"

#include "Asset/AssetLog.h"
#include "Asset/AssetMeta.h"
#include "Asset/AssetRegistry.h"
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
constexpr uint32 RecordVersion = 2;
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

    // PImportedAsset::InputHash.
    uint64 InputHash = 0;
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

PResult<PImportedFile> ReadImportedFile(const PPath& File)
{
    const PResult<PString> VirtualPath = PPaths::ToVirtualPath(File);
    if (!VirtualPath.IsOk())
    {
        return PError{VirtualPath.GetError()};
    }

    // If the file changes after this, the next check finds another time.
    const PResult<PFileInfo> Info = PFileSystem::GetFileInfo(File);
    if (!Info.IsOk())
    {
        return PError{Info.GetError()};
    }
    const PResult<uint64> Hash = HashFile(File);
    if (!Hash.IsOk())
    {
        return PError{Hash.GetError()};
    }
    return PImportedFile{VirtualPath.GetValue(), Info.GetValue(), Hash.GetValue()};
}

uint64 ComputeKey(const PAssetImporter& Importer, const PJsonValue& Settings, const PArray<PImportedFile>& Files)
{
    uint64 Key = HashText(Importer.GetName().ToString());
    Key = PHash::Combine(Key, static_cast<uint64>(Importer.GetVersion()));
    Key = PHash::Combine(Key, HashText(PJson::Write(Settings)));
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

// Keeps the entries of assets that are still in the source, and their GUIDs. Returns false if nothing changed.
bool UpdateEntries(PAssetMeta& Meta, const PArray<PImportedAsset>& Assets)
{
    const PArray<PAssetMetaEntry> OldEntries = Meta.Assets;
    Meta.Assets.Clear();
    for (const PAssetMetaEntry& Entry : OldEntries)
    {
        for (const PImportedAsset& Asset : Assets)
        {
            if (Asset.Type == Entry.Type && Asset.Name == Entry.Name)
            {
                Meta.Assets.Add(Entry);
                break;
            }
        }
    }
    const int32 KeptCount = Meta.Assets.Num();
    for (const PImportedAsset& Asset : Assets)
    {
        Meta.FindOrAdd(Asset.Type, Asset.Name);
    }
    return KeptCount != OldEntries.Num() || Meta.Assets.Num() != KeptCount;
}
}

// The last import of a source file.
struct PImportRecord
{
    uint64 Key = 0;

    // The source is the first one.
    PArray<PImportedFile> Files;
    PArray<PCachedAsset> Assets;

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
            Writer.WriteValue(Asset.InputHash);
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
            if (!Reader.ReadValue(Asset.Guid) || !Reader.ReadText(Asset.Extension) ||
                !Reader.ReadValue(Asset.InputHash))
            {
                return PError{};
            }
            Record.Assets.Add(std::move(Asset));
        }

        // The name of the file is only a hash of the path.
        if (Record.Files.IsEmpty() || !(Record.Files[0].VirtualPath == SourcePath))
        {
            return PError{};
        }
        return Record;
    }
};

namespace
{
class PPreviousImport : public PImportContext
{
public:
    // The record is null if the source was not imported before.
    PPreviousImport(const PPath& InCacheDirectory, const PAssetMeta& InMeta, const PImportRecord* InRecord)
        : CacheDirectory(InCacheDirectory),
          Meta(InMeta),
          Record(InRecord)
    {
    }

    PArray<uint8> FindPrevious(PName Type, PStringView Name, uint64 InputHash) const override
    {
        const PAssetMetaEntry* Entry = Meta.Find(Type, Name);
        const PCachedAsset* Cached = Entry && Record ? Record->Find(Entry->Guid) : nullptr;
        if (!Cached || InputHash == 0 || Cached->InputHash != InputHash)
        {
            return {};
        }
        const PPath File = CacheDirectory / PPath(GetCacheFileName(Entry->Guid, Record->Key, Cached->Extension));
        PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(File);
        if (!Bytes.IsOk() || !PAssetCacheFile::IsIntact(Bytes.GetValue()))
        {
            return {};
        }
        return std::move(Bytes.GetValue());
    }

private:
    const PPath& CacheDirectory;
    const PAssetMeta& Meta;
    const PImportRecord* Record;
};
}

void PAssetImportManager::PCacheUsage::AddRecord(const PImportRecord& Record)
{
    for (const PCachedAsset& Asset : Record.Assets)
    {
        Files.FindOrAdd(Asset.Guid).InUse.Add(GetCacheFileName(Asset.Guid, Record.Key, Asset.Extension));
        AddExtension(Asset.Extension);
    }
}

void PAssetImportManager::PCacheUsage::AddExtension(const PString& Extension)
{
    if (!Extensions.Contains(Extension))
    {
        Extensions.Add(Extension);
    }
}

PAssetImportManager::PAssetImportManager(const PPath& InCacheDirectory) : CacheDirectory(InCacheDirectory)
{
}

void PAssetImportManager::RegisterImporter(PUniquePtr<PAssetImporter> Importer)
{
    PE_ASSERT(Importer.IsValid());
    Importers.Add(std::move(Importer));
}

int32 PAssetImportManager::ImportDirectory(const PPath& Directory)
{
    int32 ImportCount = 0;
    PCacheUsage Usage;
    for (const PUniquePtr<PAssetImporter>& Importer : Importers)
    {
        for (const PString& Extension : Importer->GetExtensions())
        {
            for (const PPath& SourceFile : PFileSystem::FindFiles(Directory, Extension))
            {
                if (UpdateSource(*Importer, SourceFile, Usage))
                {
                    ++ImportCount;
                }
            }
        }
    }
    RemoveOldFiles(Usage);
    return ImportCount;
}

PResult<PArray<uint8>> PAssetImportManager::ReadCache(const PAssetInfo& Asset) const
{
    const PResult<PImportRecord> Record = PImportRecord::Load(GetRecordFile(Asset.SourcePath), Asset.SourcePath);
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

bool PAssetImportManager::UpdateSource(
    const PAssetImporter& Importer, const PPath& SourceFile, PCacheUsage& Usage) const
{
    const PResult<PString> SourcePath = PPaths::ToVirtualPath(SourceFile);
    if (!SourcePath.IsOk())
    {
        PE_LOG(LogAsset, Error, "{}", SourcePath.GetError());
        return false;
    }
    const PString& Path = SourcePath.GetValue();
    PResult<PImportRecord> OldRecord = PImportRecord::Load(GetRecordFile(Path), Path);

    PAssetMeta Meta;
    const PPath MetaFile = PAssetMeta::GetMetaFile(SourceFile);
    const bool bHasMeta = PFileSystem::Exists(MetaFile);
    if (bHasMeta)
    {
        PResult<PAssetMeta> Loaded = PAssetMeta::Load(MetaFile);
        if (!Loaded.IsOk())
        {
            // Replacing it would lose the GUIDs.
            PE_LOG(LogAsset, Error, "Failed to import {}: {}", Path, Loaded.GetError());
            if (OldRecord.IsOk())
            {
                Usage.AddRecord(OldRecord.GetValue());
            }
            return false;
        }
        Meta = std::move(Loaded.GetValue());
    }

    if (bHasMeta && OldRecord.IsOk() && IsUpToDate(Importer, Path, Meta, OldRecord.GetValue()))
    {
        Usage.AddRecord(OldRecord.GetValue());
        return false;
    }

    const double StartSeconds = PPlatformTime::GetSeconds();
    const PArray<PAssetMetaEntry> OldEntries = Meta.Assets;
    PImportRecord Record;
    const PResult<PString> Imported = ImportSource(
        Importer, SourceFile, Path, OldRecord.IsOk() ? &OldRecord.GetValue() : nullptr, Meta, Record);
    if (!Imported.IsOk())
    {
        PE_LOG(LogAsset, Error, "Failed to import {}: {}", Path, Imported.GetError());
        if (OldRecord.IsOk())
        {
            Usage.AddRecord(OldRecord.GetValue());
        }
        return false;
    }
    const double Milliseconds = (PPlatformTime::GetSeconds() - StartSeconds) * 1000.0;
    PE_LOG(LogAsset, Info, "Imported {}: {}, {:.1f} ms", Path, Imported.GetValue(), Milliseconds);

    Usage.AddRecord(Record);
    if (OldRecord.IsOk())
    {
        for (const PCachedAsset& Asset : OldRecord.GetValue().Assets)
        {
            Usage.AddExtension(Asset.Extension);
        }
    }
    for (const PAssetMetaEntry& Entry : OldEntries)
    {
        Usage.Files.FindOrAdd(Entry.Guid).bImported = true;
    }
    for (const PAssetMetaEntry& Entry : Meta.Assets)
    {
        Usage.Files.FindOrAdd(Entry.Guid).bImported = true;
    }
    return true;
}

bool PAssetImportManager::IsUpToDate(
    const PAssetImporter& Importer, const PString& SourcePath, const PAssetMeta& Meta, PImportRecord& Record) const
{
    bool bRecordChanged = false;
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
        Imported.Info = Info.GetValue();
        bRecordChanged = true;
    }

    if (!(Meta.Importer == Importer.GetName()) || Record.Key != ComputeKey(Importer, Meta.Settings, Record.Files) ||
        Meta.Assets.Num() != Record.Assets.Num())
    {
        return false;
    }
    for (const PAssetMetaEntry& Entry : Meta.Assets)
    {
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

    if (bRecordChanged)
    {
        // Otherwise every check would read the files again.
        const PResult<void> Saved = Record.Save(GetRecordFile(SourcePath));
        if (!Saved.IsOk())
        {
            PE_LOG(LogAsset, Warning, "{}", Saved.GetError());
        }
    }
    return true;
}

PResult<PString> PAssetImportManager::ImportSource(
    const PAssetImporter& Importer,
    const PPath& SourceFile,
    const PString& SourcePath,
    const PImportRecord* OldRecord,
    PAssetMeta& Meta,
    PImportRecord& OutRecord) const
{
    PResult<PImportedFile> Source = ReadImportedFile(SourceFile);
    if (!Source.IsOk())
    {
        return PError{Source.GetError()};
    }
    OutRecord.Files.Add(std::move(Source.GetValue()));

    const bool bSettingsChanged = AddMissingSettings(Meta.Settings, Importer.MakeDefaultSettings(SourceFile));
    const PResult<PImportResult> Result = Importer.Import(
        SourceFile, Meta.Settings, PPreviousImport(CacheDirectory, Meta, OldRecord));
    if (!Result.IsOk())
    {
        return PError{Result.GetError()};
    }
    for (const PPath& Dependency : Result.GetValue().Dependencies)
    {
        PResult<PImportedFile> File = ReadImportedFile(Dependency);
        if (!File.IsOk())
        {
            return PError{File.GetError()};
        }
        OutRecord.Files.Add(std::move(File.GetValue()));
    }
    OutRecord.Key = ComputeKey(Importer, Meta.Settings, OutRecord.Files);

    const PArray<PImportedAsset>& Assets = Result.GetValue().Assets;
    const bool bEntriesChanged = UpdateEntries(Meta, Assets);
    for (const PImportedAsset& Asset : Assets)
    {
        const PGuid Guid = Meta.Find(Asset.Type, Asset.Name)->Guid;
        const PPath File = CacheDirectory / PPath(GetCacheFileName(Guid, OutRecord.Key, Asset.CacheExtension));
        const PResult<void> Written = PFileSystem::WriteBytesAtomic(
            File, Asset.Bytes.GetData(), static_cast<uint64>(Asset.Bytes.Num()));
        if (!Written.IsOk())
        {
            return PError{Written.GetError()};
        }
        OutRecord.Assets.Add(PCachedAsset{Guid, Asset.CacheExtension, Asset.InputHash});
    }

    const PPath MetaFile = PAssetMeta::GetMetaFile(SourceFile);
    if (bEntriesChanged || bSettingsChanged || !(Meta.Importer == Importer.GetName()) || !PFileSystem::Exists(MetaFile))
    {
        Meta.Importer = Importer.GetName();
        const PResult<void> Saved = Meta.Save(MetaFile);
        if (!Saved.IsOk())
        {
            return PError{Saved.GetError()};
        }
    }
    const PResult<void> Saved = OutRecord.Save(GetRecordFile(SourcePath));
    if (!Saved.IsOk())
    {
        return PError{Saved.GetError()};
    }
    const PString& Summary = Result.GetValue().Summary;
    return Summary.IsEmpty() ? PString::Format("{} assets", Assets.Num()) : Summary;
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

PPath PAssetImportManager::GetRecordFile(const PString& SourcePath) const
{
    return CacheDirectory / PPath(PString::Format("{:016x}.pimport", HashText(SourcePath)));
}
