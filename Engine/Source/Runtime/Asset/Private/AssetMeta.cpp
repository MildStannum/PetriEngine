#include "Asset/AssetMeta.h"

#include "Core/Assert.h"
#include "Core/Platform/FileSystem.h"

#include <utility>

namespace
{
constexpr const char* FormatType = "Meta";

PResult<PAssetMetaEntry> ParseEntry(const PJsonValue& Json)
{
    for (const char* Key : {"Guid", "Type", "Name"})
    {
        if (Json[Key].GetString().IsEmpty())
        {
            return PError{PString::Format("\"{}\" must be a text that is not empty", Key)};
        }
    }
    const PResult<PGuid> Guid = PGuid::Parse(Json["Guid"].GetString());
    if (!Guid.IsOk())
    {
        return PError{Guid.GetError()};
    }
    if (!Guid.GetValue().IsValid())
    {
        return PError{"The GUID is zero"};
    }

    PAssetMetaEntry Entry;
    Entry.Guid = Guid.GetValue();
    Entry.Type = PName(PStringView(Json["Type"].GetString()));
    Entry.Name = Json["Name"].GetString();
    Entry.bMissing = Json["Missing"].GetBool();
    return Entry;
}

PResult<PAssetMeta> ParseMeta(const PJsonValue& Json)
{
    if (!(Json["Type"].GetString() == FormatType))
    {
        return PError{PString::Format("\"Type\" must be \"{}\"", FormatType)};
    }
    if (Json["Version"].GetNumber() != PAssetMeta::FormatVersion)
    {
        return PError{PString::Format("\"Version\" must be {}", PAssetMeta::FormatVersion)};
    }

    PAssetMeta Meta;
    Meta.Importer = PName(PStringView(Json["Importer"].GetString()));
    if (Json.Contains("Settings"))
    {
        Meta.Settings = Json["Settings"];
        if (!Meta.Settings.IsObject())
        {
            return PError{"\"Settings\" must be an object"};
        }
    }

    const PJsonValue& Assets = Json["Assets"];
    if (!Assets.IsArray())
    {
        return PError{"\"Assets\" must be an array"};
    }
    for (int32 Index = 0; Index < Assets.Num(); ++Index)
    {
        PResult<PAssetMetaEntry> Entry = ParseEntry(Assets[Index]);
        if (!Entry.IsOk())
        {
            return PError{PString::Format("Asset {}: {}", Index, Entry.GetError())};
        }
        Meta.Assets.Add(std::move(Entry.GetValue()));
    }
    return Meta;
}
}

const PAssetMetaEntry* PAssetMeta::Find(PName Type, PStringView Name) const
{
    for (const PAssetMetaEntry& Entry : Assets)
    {
        if (Entry.Type == Type && Entry.Name == Name)
        {
            return &Entry;
        }
    }
    return nullptr;
}

const PAssetMetaEntry& PAssetMeta::FindOrAdd(PName Type, PStringView Name)
{
    // Load() would fail for them.
    PE_ASSERT(!Type.IsNone() && !Name.IsEmpty());
    for (PAssetMetaEntry& Entry : Assets)
    {
        if (Entry.Type == Type && Entry.Name == Name)
        {
            Entry.bMissing = false;
            return Entry;
        }
    }
    return Assets.Emplace(PAssetMetaEntry{PGuid::Generate(), Type, PString(Name)});
}

PResult<PAssetMeta> PAssetMeta::Load(const PPath& File)
{
    const PResult<PJsonValue> Json = PJson::Load(File);
    if (!Json.IsOk())
    {
        // This message has the path.
        return PError{Json.GetError()};
    }
    PResult<PAssetMeta> Meta = ParseMeta(Json.GetValue());
    if (!Meta.IsOk())
    {
        return PError{PString::Format("{}: {}", File, Meta.GetError())};
    }
    return Meta;
}

PResult<void> PAssetMeta::Save(const PPath& File) const
{
    PJsonValue Entries = PJsonValue::MakeArray();
    for (const PAssetMetaEntry& Entry : Assets)
    {
        PJsonValue Json = PJsonValue::MakeObject();
        Json.Set("Guid", PStringView(Entry.Guid.ToString()));
        Json.Set("Type", PStringView(Entry.Type.ToString()));
        Json.Set("Name", PStringView(Entry.Name));
        if (Entry.bMissing)
        {
            Json.Set("Missing", true);
        }
        Entries.Add(std::move(Json));
    }

    PJsonValue Root = PJsonValue::MakeObject();
    Root.Set("Type", FormatType);
    Root.Set("Version", FormatVersion);
    Root.Set("Importer", PStringView(Importer.ToString()));
    Root.Set("Settings", Settings);
    Root.Set("Assets", std::move(Entries));

    // A lost file would lose the GUIDs.
    const PString Text = PJson::Write(Root);
    return PFileSystem::WriteBytesAtomic(File, Text.CStr(), static_cast<uint64>(Text.Length()));
}

PPath PAssetMeta::GetMetaFile(const PPath& SourceFile)
{
    return PPath(SourceFile.ToString() + FileExtension);
}
