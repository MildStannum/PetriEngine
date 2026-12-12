#pragma once

#include "Asset/AssetImporter.h"

class PJobQueue;

// Makes a texture asset with mips and BC compression from an image file.
// The Settings have "Usage", a name of PTextureContent, and "Compress", a bool.
class PTextureImporter : public PAssetImporter
{
public:
    static constexpr int32 Version = 1;

    // Compresses on the threads of the queue.
    explicit PTextureImporter(PJobQueue& InJobQueue);

    PName GetName() const override;
    int32 GetVersion() const override;
    PArray<PString> GetExtensions() const override;

    // Does not guess the usage from the name of the file.
    PJsonValue MakeDefaultSettings(const PPath& SourceFile) const override;
    PResult<PImportResult> Import(const PPath& SourceFile, const PJsonValue& Settings) const override;

private:
    PJobQueue& JobQueue;
};
