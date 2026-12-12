#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"

struct PAssetMetaEntry
{
    PGuid Guid;
    PName Type;
    PString Name;
};

// The .pmeta file next to a source file: how it was imported and which assets it holds.
struct PAssetMeta
{
    static constexpr int32 FormatVersion = 1;
    static constexpr const char* FileExtension = ".pmeta";

    PName Importer;

    // A JSON object that the importer defines.
    PJsonValue Settings = PJsonValue::MakeObject();
    PArray<PAssetMetaEntry> Assets;

    // nullptr if the source has no asset of the type and name.
    const PAssetMetaEntry* Find(PName Type, PStringView Name) const;

    // Adds an entry with a new GUID if there is none. An importer calls it for each asset it makes,
    // so that importing again keeps the GUIDs. The reference is valid until the next entry is added.
    const PAssetMetaEntry& FindOrAdd(PName Type, PStringView Name);

    static PResult<PAssetMeta> Load(const PPath& File);
    PResult<void> Save(const PPath& File) const;

    // "Hero.glb" gives "Hero.glb.pmeta".
    static PPath GetMetaFile(const PPath& SourceFile);
};
