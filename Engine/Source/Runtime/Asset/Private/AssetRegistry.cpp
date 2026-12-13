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
    for (const PPath& MetaFile : PFileSystem::FindFiles(Directory, PAssetMeta::FileExtension))
    {
        RegisterMetaFile(MetaFile);
    }
}

void PAssetRegistry::UpdateSource(const PPath& MetaFile)
{
    const PPath SourceFile = GetSourceFile(MetaFile);
    const PResult<PString> SourcePath = PPaths::ToVirtualPath(SourceFile);
    if (SourcePath.IsOk())
    {
        RemoveSource(SourcePath.GetValue());
    }
    if (PFileSystem::Exists(SourceFile) && PFileSystem::Exists(MetaFile))
    {
        RegisterMetaFile(MetaFile);
    }
}

bool PAssetRegistry::Register(const PAssetInfo& Info)
{
    PE_ASSERT(Info.Guid.IsValid() && !Info.Type.IsNone() && !Info.VirtualPath.IsEmpty());
    if (const PAssetInfo* Existing = Find(Info.Guid))
    {
        PE_LOG(
            LogAsset,
            Error,
            "Skipped {}: {} already has the GUID {}",
            Info.VirtualPath,
            Existing->VirtualPath,
            Info.Guid.ToString());
        return false;
    }
    if (FindByPath(Info.VirtualPath))
    {
        PE_LOG(LogAsset, Error, "Skipped {}: Another asset already has this path", Info.VirtualPath);
        return false;
    }
    const int32 Index = Assets.Add(Info);
    GuidToIndex.Add(Info.Guid, Index);
    PathToIndex.Add(Info.VirtualPath, Index);
    return true;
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

void PAssetRegistry::RegisterMetaFile(const PPath& MetaFile)
{
    const PPath SourceFile = GetSourceFile(MetaFile);
    const PResult<PString> SourcePath = PPaths::ToVirtualPath(SourceFile);
    if (!SourcePath.IsOk())
    {
        PE_LOG(LogAsset, Error, "{}", SourcePath.GetError());
        return;
    }
    if (!PFileSystem::Exists(SourceFile))
    {
        PE_LOG(LogAsset, Warning, "{}: The source file does not exist", MetaFile);
        return;
    }
    const PResult<PAssetMeta> Meta = PAssetMeta::Load(MetaFile);
    if (!Meta.IsOk())
    {
        PE_LOG(LogAsset, Error, "{}", Meta.GetError());
        return;
    }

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
        Register(Info);
    }
}

void PAssetRegistry::RemoveSource(const PString& SourcePath)
{
    const PArray<PAssetInfo> OldAssets = std::exchange(Assets, {});
    GuidToIndex.Clear();
    PathToIndex.Clear();
    for (const PAssetInfo& Info : OldAssets)
    {
        if (Info.SourcePath != SourcePath)
        {
            Register(Info);
        }
    }
}
