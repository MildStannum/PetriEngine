#include "Asset/MaterialImporter.h"

#include "Asset/MaterialData.h"

#include <utility>

PName PMaterialImporter::GetName() const
{
    return "Material";
}

int32 PMaterialImporter::GetVersion() const
{
    return (Version << 16) | static_cast<int32>(PMaterialData::FormatVersion);
}

PArray<PString> PMaterialImporter::GetExtensions() const
{
    return {PMaterialData::FileExtension};
}

PName PMaterialImporter::GetSingleAssetType() const
{
    return PMaterialData::TypeName;
}

PResult<PImportResult>
PMaterialImporter::Import(const PPath& SourceFile, const PJsonValue&, const std::atomic<bool>&) const
{
    const PResult<PJsonValue> Json = PJson::Load(SourceFile);
    if (!Json.IsOk())
    {
        return PError{Json.GetError()};
    }
    const PResult<PMaterialData> Material = PMaterialData::FromJson(Json.GetValue(), SourceFile.ToString());
    if (!Material.IsOk())
    {
        return PError{Material.GetError()};
    }

    PImportedAsset Asset;
    Asset.Type = PMaterialData::TypeName;
    Asset.Name = SourceFile.GetStem();
    Asset.CacheExtension = PMaterialData::CacheExtension;
    Asset.Bytes = Material.GetValue().Serialize();

    PImportResult Imported;
    Imported.Summary = Material.GetValue().Surface;
    Imported.Assets.Add(std::move(Asset));
    return Imported;
}
