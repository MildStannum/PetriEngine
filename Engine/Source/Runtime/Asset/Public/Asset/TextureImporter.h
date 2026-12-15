#pragma once

#include "Asset/AssetImporter.h"
#include "Asset/TextureData.h"

class PJobQueue;

// Makes a texture asset with mips and BC compression from an image file.
// The Settings have "Usage", a name of PTextureContent, and the bools "Compress" and "FlipGreen", which only changes
// normal maps.
class PTextureImporter : public PAssetImporter
{
public:
    static constexpr int32 Version = 2;

    // Compresses on the threads of the queue.
    explicit PTextureImporter(PJobQueue& InJobQueue);

    PName GetName() const override;
    int32 GetVersion() const override;
    PArray<PString> GetExtensions() const override;

    // Does not guess the usage from the name of the file. HDR images are not compressed by default, because BC6H is
    // slow.
    PJsonValue MakeDefaultSettings(const PPath& SourceFile) const override;
    PName GetSingleAssetType() const override;
    PResult<PImportResult>
    Import(const PPath& SourceFile, const PJsonValue& Settings, const std::atomic<bool>& bStop) const override;

    // Settings with only the usage, for PSettingsSuggestion.
    static PJsonValue MakeUsageSettings(PTextureContent Content);

private:
    PJobQueue& JobQueue;
};
