#pragma once

#include "Asset/AssetImporter.h"

class PJobQueue;

// Makes a mesh asset from each mesh of a .gltf or a .glb, a texture asset from each image inside the file, and a model
// asset from the nodes of its default scene. Images in files of their own belong to the texture importer.
// The Settings have "CompressTextures", a bool.
class PGltfImporter : public PAssetImporter
{
public:
    static constexpr int32 Version = 4;

    // Compresses textures on the threads of the queue.
    explicit PGltfImporter(PJobQueue& InJobQueue);

    PName GetName() const override;
    int32 GetVersion() const override;
    PArray<PString> GetExtensions() const override;
    PJsonValue MakeDefaultSettings(const PPath& SourceFile) const override;
    PResult<PImportResult>
    Import(const PPath& SourceFile, const PJsonValue& Settings, const PImportContext& Context) const override;

private:
    PJobQueue& JobQueue;
};
