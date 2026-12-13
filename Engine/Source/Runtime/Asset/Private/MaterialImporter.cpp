#include "Asset/MaterialImporter.h"

#include "Asset/MaterialData.h"

#include <utility>

namespace
{
PResult<PMaterialValue> ReadValue(const PJsonMember& Member)
{
    const PJsonValue& Json = Member.Value;
    PMaterialValue Value;
    Value.Name = Member.Key;
    if (Json.IsNumber())
    {
        Value.Components.Add(Json.GetNumber());
        return Value;
    }
    if (Json.IsObject())
    {
        PResult<PAssetReference> Texture = PAssetReference::FromJson(Json);
        if (!Texture.IsOk())
        {
            return PError{PString::Format("\"{}\": \"Guid\" must be the GUID of a texture", Member.Key)};
        }
        Value.Texture = std::move(Texture.GetValue());
        return Value;
    }

    bool bValid = Json.IsArray() && Json.Num() > 0;
    for (int32 Index = 0; bValid && Index < Json.Num(); ++Index)
    {
        bValid = Json[Index].IsNumber();
        Value.Components.Add(Json[Index].GetNumber());
    }
    if (!bValid)
    {
        return PError{PString::Format("\"{}\" must be a number, an array of numbers or a texture", Member.Key)};
    }
    return Value;
}

PResult<PMaterialData> ReadMaterial(const PJsonValue& Json)
{
    if (!(Json["Type"].GetString() == PMaterialData::TypeName.ToString()))
    {
        return PError{PString::Format("\"Type\" must be \"{}\"", PMaterialData::TypeName)};
    }
    if (Json["Version"].GetNumber() != PMaterialImporter::FileVersion)
    {
        return PError{PString::Format("\"Version\" must be {}", PMaterialImporter::FileVersion)};
    }

    PMaterialData Material;
    Material.Surface = Json["Surface"].GetString();
    if (Material.Surface.IsEmpty())
    {
        return PError{"\"Surface\" must be the virtual path of a surface shader"};
    }
    const PJsonValue& Values = Json["Values"];
    if (!Values.IsObject())
    {
        return PError{"\"Values\" must be an object"};
    }
    for (const PJsonMember& Member : Values.GetMembers())
    {
        PResult<PMaterialValue> Value = ReadValue(Member);
        if (!Value.IsOk())
        {
            return PError{Value.GetError()};
        }
        Material.Values.Add(std::move(Value.GetValue()));
    }
    return Material;
}
}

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
    return {".pmaterial"};
}

PResult<PImportResult> PMaterialImporter::Import(const PPath& SourceFile, const PJsonValue&) const
{
    const PResult<PJsonValue> Json = PJson::Load(SourceFile);
    if (!Json.IsOk())
    {
        return PError{Json.GetError()};
    }
    const PResult<PMaterialData> Material = ReadMaterial(Json.GetValue());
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
