#pragma once

#include "Asset/AssetImporter.h"

// Makes a mesh asset from each mesh of a .gltf or a .glb, and a model asset from the nodes of its default scene.
// Extracts the images inside the file, and suggests the usage of the images that the materials use.
class PGltfImporter : public PAssetImporter
{
public:
    static constexpr int32 Version = 5;

    PName GetName() const override;
    int32 GetVersion() const override;
    PArray<PString> GetExtensions() const override;
    bool AffectsOtherSources() const override;
    PResult<PImportResult> Import(const PPath& SourceFile, const PJsonValue& Settings) const override;
};
