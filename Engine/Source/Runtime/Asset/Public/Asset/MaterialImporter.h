#pragma once

#include "Asset/AssetImporter.h"

// Makes a material asset from a .pmaterial, a JSON file with the path of a surface shader and values for its
// parameters. Does not check that the values fit the surface.
class PMaterialImporter : public PAssetImporter
{
public:
    static constexpr int32 Version = 1;

    // Of the .pmaterial.
    static constexpr int32 FileVersion = 1;

    PName GetName() const override;
    int32 GetVersion() const override;
    PArray<PString> GetExtensions() const override;
    PResult<PImportResult> Import(const PPath& SourceFile, const PJsonValue& Settings) const override;
};
