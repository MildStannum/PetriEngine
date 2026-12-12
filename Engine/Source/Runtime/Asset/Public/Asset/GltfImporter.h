#pragma once

#include "Asset/AssetImporter.h"

// Makes a mesh asset from each mesh of a .gltf or a .glb.
class PGltfImporter : public PAssetImporter
{
public:
    static constexpr int32 Version = 1;

    PName GetName() const override;
    int32 GetVersion() const override;
    PArray<PString> GetExtensions() const override;
    PResult<PImportResult> Import(const PPath& SourceFile, const PJsonValue& Settings) const override;
};
