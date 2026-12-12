#pragma once

#include "Asset/AssetImporter.h"

// Makes a mesh asset from each mesh of a .gltf or a .glb, and a model asset from the nodes of its default scene.
class PGltfImporter : public PAssetImporter
{
public:
    static constexpr int32 Version = 3;

    PName GetName() const override;
    int32 GetVersion() const override;
    PArray<PString> GetExtensions() const override;
    PResult<PImportResult> Import(const PPath& SourceFile, const PJsonValue& Settings) const override;
};
