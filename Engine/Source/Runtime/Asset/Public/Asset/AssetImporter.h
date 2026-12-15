#pragma once

#include "Asset/MaterialData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Result.h"

#include <atomic>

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

// A texture parameter of a generated material. The manager finds the GUID of the texture.
struct PGeneratedTexture
{
    PString Name;

    // Into PImportResult::ExtractedFiles. IndexNone if File is the image.
    int32 ExtractedFile = IndexNone;
    PPath File;
};

// A material file the importer wants next to the source. If a file has the name, it is used as it is.
struct PGeneratedMaterial
{
    // The object in the settings that gives each slot a material. The manager adds the slot.
    static constexpr const char* SettingsKey = "Materials";
    PString Slot;

    // Without the extension.
    PString BaseName;

    // Without the textures.
    PMaterialData Data;
    PArray<PGeneratedTexture> Textures;
};

struct PImportResult
{
    PArray<PImportedAsset> Assets;

    // Files other than the source that were read, such as the .bin of a .gltf.
    PArray<PImportDependency> Dependencies;

    PArray<PExtractedFile> ExtractedFiles;
    PArray<PSettingsSuggestion> Suggestions;
    PArray<PGeneratedMaterial> Materials;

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

    // For an importer that makes one asset of each source, with the name of the file. None for the others.
    virtual PName GetSingleAssetType() const
    {
        return PName();
    }

    // Whether Import() can extract files, suggest settings or generate materials. Such sources are imported before the
    // others.
    virtual bool AffectsOtherSources() const
    {
        return false;
    }

    // Another thread can set bStop to end the import soon. The result does not matter then.
    virtual PResult<PImportResult>
    Import(const PPath& SourceFile, const PJsonValue& Settings, const std::atomic<bool>& bStop) const = 0;
};
