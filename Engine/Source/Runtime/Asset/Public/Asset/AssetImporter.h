#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Result.h"

struct PImportedAsset
{
    // No two assets of a source have the same type and name.
    PName Type;
    PString Name;

    // The extension of the cache file, such as ".pmesh".
    PString CacheExtension;

    // The whole cache file.
    PArray<uint8> Bytes;

    // What the bytes were made from. An asset with the same type, name and hash can be reused at the next import.
    // 0 if the asset is always made again.
    uint64 InputHash = 0;
};

struct PImportDependency
{
    PPath Path;

    // Taken before the file was read.
    PFileInfo Info;
};

struct PImportResult
{
    PArray<PImportedAsset> Assets;

    // Files other than the source that were read, such as the .bin of a .gltf.
    PArray<PImportDependency> Dependencies;

    // What was made, for the log. Empty shows the number of assets.
    PString Summary;
};

// What an importer can ask about the last import of the same source.
class PImportContext
{
public:
    virtual ~PImportContext() = default;

    // The cache file of the asset with this type and name, if it was made from the same input. Empty if not.
    virtual PArray<uint8> FindPrevious(PName Type, PStringView Name, uint64 InputHash) const = 0;
};

// Turns a source file into assets. Has no state, so one instance imports every file. Import() can run on any thread.
class PAssetImporter
{
public:
    virtual ~PAssetImporter() = default;

    // Goes to the .pmeta.
    virtual PName GetName() const = 0;

    // Changes when the same source would give different cache files, so it covers the versions of their formats too.
    // Part of the cache key.
    virtual int32 GetVersion() const = 0;

    // With the dot, in lowercase.
    virtual PArray<PString> GetExtensions() const = 0;

    // The keys that are missing in the Settings of the .pmeta are filled from this before importing.
    virtual PJsonValue MakeDefaultSettings(const PPath&) const
    {
        return PJsonValue::MakeObject();
    }

    virtual PResult<PImportResult>
    Import(const PPath& SourceFile, const PJsonValue& Settings, const PImportContext& Context) const = 0;
};
