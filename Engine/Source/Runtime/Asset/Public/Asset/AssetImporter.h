#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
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
};

struct PImportDependency
{
    PPath Path;

    // Taken before the file was read.
    PFileInfo Info;
};

// A file the importer wants next to the source, such as an image inside a .glb.
struct PExtractedFile
{
    // Without the extension. The manager adds a number if another file has the name.
    PString BaseName;

    // With the dot.
    PString Extension;
    PArray<uint8> Bytes;

    // For the .pmeta of the file if it has none. Null if there is nothing to suggest.
    PJsonValue SuggestedSettings;
};

// Settings for another source that has no .pmeta yet.
struct PSettingsSuggestion
{
    PPath File;
    PJsonValue Settings;
};

struct PImportResult
{
    PArray<PImportedAsset> Assets;

    // Files other than the source that were read, such as the .bin of a .gltf.
    PArray<PImportDependency> Dependencies;

    PArray<PExtractedFile> ExtractedFiles;
    PArray<PSettingsSuggestion> Suggestions;

    // What was made, for the log. Empty shows the number of assets.
    PString Summary;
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

    // Whether Import() can extract files or suggest settings. Such sources are imported before the others.
    virtual bool AffectsOtherSources() const
    {
        return false;
    }

    virtual PResult<PImportResult> Import(const PPath& SourceFile, const PJsonValue& Settings) const = 0;
};
