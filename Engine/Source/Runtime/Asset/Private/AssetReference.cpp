#include "Asset/AssetReference.h"

#include "Core/Misc/BinaryStream.h"

PJsonValue PAssetReference::ToJson() const
{
    PJsonValue Json = PJsonValue::MakeObject();
    Json.Set("Guid", PStringView(Guid.ToString()));
    Json.Set("Path", PStringView(Path));
    return Json;
}

PResult<PAssetReference> PAssetReference::FromJson(const PJsonValue& Json)
{
    const PResult<PGuid> Guid = PGuid::Parse(Json["Guid"].GetString());
    if (!Guid.IsOk())
    {
        return PError{Guid.GetError()};
    }
    return PAssetReference{Guid.GetValue(), Json["Path"].GetString()};
}

void PAssetReference::Write(PBinaryWriter& Writer) const
{
    Writer.WriteValue(Guid);
    Writer.WriteText(Path);
}

bool PAssetReference::Read(PBinaryReader& Reader)
{
    return Reader.ReadValue(Guid) && Reader.ReadText(Path);
}
