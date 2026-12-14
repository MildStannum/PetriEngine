#include "Asset/AssetRegistry.h"

#include "Asset/AssetLog.h"
#include "Asset/AssetMeta.h"
#include "Core/Assert.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"

#include <utility>

namespace
{
// "Hero.glb.pmeta" gives "Hero.glb".
PPath GetSourceFile(const PPath& MetaFile)
{
    const PString MetaPath = MetaFile.ToString();
    return PPath(PStringView(MetaPath).LeftChop(PStringView(PAssetMeta::FileExtension).Length()));
}
}

void PAssetRegistry::ScanDirectory(const PPath& Directory)
{
    const PArray<PPath> MetaFiles = PFileSystem::FindFiles(Directory, PAssetMeta::FileExtension);
    for (const PPath& MetaFile : MetaFiles)
    {
        if (!PFileSystem::Exists(GetSourceFile(MetaFile)))
        {
            PE_LOG(LogAsset, Warning, "{}: The source file does not exist", MetaFile);
        }
    }
    UpdateSources({}, MetaFiles);
}

void PAssetRegistry::UpdateSources(const PArray<PPath>& RemovedMetaFiles, const PArray<PPath>& ChangedMetaFiles)
{
    const PArray<PRejectedMetaFile> OldRejected = std::exchange(RejectedMetaFiles, {});

    PArray<PPath> MetaFiles = ChangedMetaFiles;
    for (const PRejectedMetaFile& Rejected : OldRejected)
    {
        if (!RemovedMetaFiles.Contains(Rejected.Path) && !MetaFiles.Contains(Rejected.Path))
        {
            MetaFiles.Add(Rejected.Path);
        }
    }
    if (RemovedMetaFiles.IsEmpty() && MetaFiles.IsEmpty())
    {
        return;
    }

    PArray<PString> OldSources;
    for (const PPath& MetaFile : RemovedMetaFiles)
    {
        const PResult<PString> SourcePath = PPaths::ToVirtualPath(GetSourceFile(MetaFile));
        if (SourcePath.IsOk())
        {
            OldSources.Add(SourcePath.GetValue());
        }
    }

    struct PNewSource
    {
        PPath MetaFile;

        // It already has the GUIDs of these. They come first, so that a copy of the source does not take them.
        PArray<PAssetInfo> KeptAssets;
        PArray<PAssetInfo> NewAssets;
        PArray<PString> Errors;
    };
    PArray<PNewSource> NewSources;
    for (const PPath& MetaFile : MetaFiles)
    {
        const PPath SourceFile = GetSourceFile(MetaFile);
        const PResult<PString> SourcePath = PPaths::ToVirtualPath(SourceFile);
        if (!SourcePath.IsOk())
        {
            PE_LOG(LogAsset, Error, "{}", SourcePath.GetError());
            continue;
        }
        if (PFileSystem::Exists(SourceFile) && PFileSystem::Exists(MetaFile))
        {
            const PResult<PAssetMeta> Meta = PAssetMeta::Load(MetaFile);
            if (!Meta.IsOk())
            {
                RejectedMetaFiles.Add({MetaFile, {Meta.GetError()}});
                continue;
            }
            PNewSource& Source = NewSources.Emplace();
            Source.MetaFile = MetaFile;
            for (const PAssetMetaEntry& Entry : Meta.GetValue().Assets)
            {
                if (Entry.bMissing)
                {
                    continue;
                }
                PAssetInfo Info;
                Info.Guid = Entry.Guid;
                Info.Type = Entry.Type;
                Info.Name = Entry.Name;
                Info.VirtualPath = MakeVirtualPath(SourcePath.GetValue(), Entry.Type, Entry.Name);
                Info.SourcePath = SourcePath.GetValue();
                Info.Revision = Revision + 1;
                const PAssetInfo* Old = Find(Entry.Guid);
                const bool bKept = Old && Old->SourcePath == Info.SourcePath;
                (bKept ? Source.KeptAssets : Source.NewAssets).Add(std::move(Info));
            }
        }
        OldSources.Add(SourcePath.GetValue());
    }

    RemoveSources(OldSources);
    const auto AddAssets = [this](const PArray<PAssetInfo>& Infos, PArray<PString>& Errors)
    {
        for (const PAssetInfo& Info : Infos)
        {
            const PResult<void> Added = Add(Info);
            if (!Added.IsOk())
            {
                Errors.Add(Added.GetError());
            }
        }
    };
    for (PNewSource& Source : NewSources)
    {
        AddAssets(Source.KeptAssets, Source.Errors);
    }
    for (PNewSource& Source : NewSources)
    {
        AddAssets(Source.NewAssets, Source.Errors);
        if (!Source.Errors.IsEmpty())
        {
            RejectedMetaFiles.Add({Source.MetaFile, std::move(Source.Errors)});
        }
    }

    PArray<PString> LoggedErrors;
    for (const PRejectedMetaFile& Rejected : OldRejected)
    {
        LoggedErrors.Append(Rejected.Errors);
    }
    for (const PRejectedMetaFile& Rejected : RejectedMetaFiles)
    {
        for (const PString& Error : Rejected.Errors)
        {
            if (!LoggedErrors.Contains(Error))
            {
                PE_LOG(LogAsset, Error, "{}", Error);
            }
        }
    }
}

bool PAssetRegistry::Register(const PAssetInfo& Info)
{
    const PResult<void> Added = Add(Info);
    if (!Added.IsOk())
    {
        PE_LOG(LogAsset, Error, "{}", Added.GetError());
    }
    return Added.IsOk();
}

const PAssetInfo* PAssetRegistry::Find(const PGuid& Guid) const
{
    const int32* Index = GuidToIndex.Find(Guid);
    return Index ? &Assets[*Index] : nullptr;
}

const PAssetInfo* PAssetRegistry::FindByPath(PStringView VirtualPath) const
{
    const int32* Index = PathToIndex.Find(PString(VirtualPath));
    return Index ? &Assets[*Index] : nullptr;
}

const PAssetInfo* PAssetRegistry::Resolve(const PAssetReference& Reference) const
{
    if (const PAssetInfo* Info = Find(Reference.Guid))
    {
        return Info;
    }
    const PAssetInfo* Info = FindByPath(Reference.Path);
    if (Info)
    {
        PE_LOG(
            LogAsset,
            Warning,
            "No asset has the GUID {}. Using {}, which has the GUID {}",
            Reference.Guid.ToString(),
            Info->VirtualPath,
            Info->Guid.ToString());
    }
    return Info;
}

PAssetReference PAssetRegistry::MakeReference(const PGuid& Guid) const
{
    const PAssetInfo* Info = Find(Guid);
    return {Guid, Info ? Info->VirtualPath : PString()};
}

int32 PAssetRegistry::Num() const
{
    return Assets.Num();
}

uint64 PAssetRegistry::GetRevision() const
{
    return Revision;
}

PArray<PAssetInfo> PAssetRegistry::GetAssets(PName Type) const
{
    PArray<PAssetInfo> Result;
    for (const PAssetInfo& Info : Assets)
    {
        if (Type.IsNone() || Info.Type == Type)
        {
            Result.Add(Info);
        }
    }
    Result.Sort(
        [](const PAssetInfo& A, const PAssetInfo& B)
        {
            return A.VirtualPath < B.VirtualPath;
        });
    return Result;
}

PString PAssetRegistry::MakeVirtualPath(PStringView SourcePath, PName Type, PStringView Name)
{
    return PString::Format("{}:{}/{}", SourcePath, Type, Name);
}

PResult<void> PAssetRegistry::Add(const PAssetInfo& Info)
{
    PE_ASSERT(Info.Guid.IsValid() && !Info.Type.IsNone() && !Info.VirtualPath.IsEmpty());
    if (const PAssetInfo* Existing = Find(Info.Guid))
    {
        return PError{PString::Format(
            "Skipped {}: {} already has the GUID {}. If its source was copied with the .pmeta, delete the .pmeta of "
            "the copy to import it as a new asset",
            Info.VirtualPath,
            Existing->VirtualPath,
            Info.Guid.ToString())};
    }
    if (FindByPath(Info.VirtualPath))
    {
        return PError{PString::Format("Skipped {}: Another asset already has this path", Info.VirtualPath)};
    }
    ++Revision;
    const int32 Index = Assets.Add(Info);
    GuidToIndex.Add(Info.Guid, Index);
    PathToIndex.Add(Info.VirtualPath, Index);
    return {};
}

void PAssetRegistry::RemoveSources(const PArray<PString>& SourcePaths)
{
    ++Revision;
    const PArray<PAssetInfo> OldAssets = std::exchange(Assets, {});
    GuidToIndex.Clear();
    PathToIndex.Clear();
    for (const PAssetInfo& Info : OldAssets)
    {
        if (!SourcePaths.Contains(Info.SourcePath))
        {
            Register(Info);
        }
    }
}
