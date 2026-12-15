#pragma once

#include "Asset/AssetImporter.h"

// Makes a mesh asset from each mesh of a .gltf or a .glb, and a model asset from the nodes of its default scene.
// Makes a skeleton asset from each skin of these nodes. Its bones are the joints and the nodes between them, which are
// then not in the model. A mesh with a skeleton is a child of the node above the bones. It can only have one skeleton
// and four bones for a vertex.
// Makes an animation asset from each animation that moves these nodes or the morph targets of their meshes. Leaves out
// the nodes of meshes that bones move, but not their morph targets.
// "Materials" in the settings gives the slots of the meshes their default materials, by the name of the slot.
// Extracts the images inside the file, and suggests the usage of the images that the materials use. Generates a
// material for each slot that is not in "Materials".
class PGltfImporter : public PAssetImporter
{
public:
    static constexpr int32 Version = 16;

    PName GetName() const override;
    int32 GetVersion() const override;
    PArray<PString> GetExtensions() const override;
    PJsonValue MakeDefaultSettings(const PPath& SourceFile) const override;
    bool AffectsOtherSources() const override;
    PResult<PImportResult>
    Import(const PPath& SourceFile, const PJsonValue& Settings, const std::atomic<bool>& bStop) const override;
};
