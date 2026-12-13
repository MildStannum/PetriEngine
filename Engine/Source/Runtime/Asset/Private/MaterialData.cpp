#include "Asset/MaterialData.h"

#include "Asset/AssetLog.h"
#include "AssetCacheFile.h"

#include <iterator>
#include <utility>

namespace
{
constexpr const char* FileType = "PMAT";

bool ReadValues(PBinaryReader& Reader, PArray<PMaterialValue>& OutValues)
{
    uint32 Count = 0;
    if (!Reader.ReadValue(Count))
    {
        return false;
    }
    for (uint32 Index = 0; Index < Count; ++Index)
    {
        PMaterialValue Value;
        if (!Reader.ReadText(Value.Name) || !Reader.ReadArray(Value.Components) || !Value.Texture.Read(Reader))
        {
            return false;
        }
        OutValues.Add(std::move(Value));
    }
    return true;
}

PBlendMode FindBlendMode(const PString& Name, const PString& LogName)
{
    for (int32 Index = 0; Index < static_cast<int32>(std::size(PMaterialData::BlendModeNames)); ++Index)
    {
        if (Name == PMaterialData::BlendModeNames[Index])
        {
            return static_cast<PBlendMode>(Index);
        }
    }
    PE_LOG(LogAsset, Warning, "{}: There is no blend mode '{}'. Using 'Opaque'", LogName, Name);
    return PBlendMode::Opaque;
}

PResult<PMaterialValue> ReadJsonValue(const PJsonMember& Member)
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
}

PJsonValue PMaterialData::ToJson() const
{
    PJsonValue JsonValues = PJsonValue::MakeObject();
    for (const PMaterialValue& Value : Values)
    {
        if (Value.Components.IsEmpty())
        {
            JsonValues.Set(Value.Name, Value.Texture.ToJson());
            continue;
        }
        if (Value.Components.Num() == 1)
        {
            JsonValues.Set(Value.Name, Value.Components[0]);
            continue;
        }
        PJsonValue Components = PJsonValue::MakeArray();
        for (const double Component : Value.Components)
        {
            Components.Add(Component);
        }
        JsonValues.Set(Value.Name, std::move(Components));
    }

    PJsonValue Json = PJsonValue::MakeObject();
    Json.Set("Type", PStringView(TypeName.ToString()));
    Json.Set("Version", FileVersion);
    Json.Set("Surface", PStringView(Surface));
    if (!(ShadingModel == DefaultShadingModel))
    {
        Json.Set("ShadingModel", PStringView(ShadingModel));
    }
    if (BlendMode != PBlendMode::Opaque)
    {
        Json.Set("BlendMode", BlendModeNames[static_cast<int32>(BlendMode)]);
    }
    if (BlendMode == PBlendMode::Masked && AlphaCutoff != DefaultAlphaCutoff)
    {
        Json.Set("AlphaCutoff", AlphaCutoff);
    }
    if (bTwoSided)
    {
        Json.Set("TwoSided", true);
    }
    Json.Set("Values", std::move(JsonValues));
    return Json;
}

PResult<PMaterialData> PMaterialData::FromJson(const PJsonValue& Json, const PString& LogName)
{
    if (!(Json["Type"].GetString() == TypeName.ToString()))
    {
        return PError{PString::Format("\"Type\" must be \"{}\"", TypeName)};
    }
    if (Json["Version"].GetNumber() != FileVersion)
    {
        return PError{PString::Format("\"Version\" must be {}", FileVersion)};
    }

    PMaterialData Material;
    Material.Surface = Json["Surface"].GetString();
    if (Material.Surface.IsEmpty())
    {
        return PError{"\"Surface\" must be the virtual path of a surface shader"};
    }
    if (Json.Contains("ShadingModel"))
    {
        Material.ShadingModel = Json["ShadingModel"].GetString();
        if (Material.ShadingModel.IsEmpty())
        {
            return PError{"\"ShadingModel\" must be the name of a shading model"};
        }
    }
    if (Json.Contains("BlendMode"))
    {
        Material.BlendMode = FindBlendMode(PString(Json["BlendMode"].GetString()), LogName);
    }
    if (Json.Contains("AlphaCutoff"))
    {
        if (!Json["AlphaCutoff"].IsNumber())
        {
            return PError{"\"AlphaCutoff\" must be a number"};
        }
        Material.AlphaCutoff = static_cast<float>(Json["AlphaCutoff"].GetNumber());
    }
    if (Json.Contains("TwoSided"))
    {
        if (!Json["TwoSided"].IsBool())
        {
            return PError{"\"TwoSided\" must be true or false"};
        }
        Material.bTwoSided = Json["TwoSided"].GetBool();
    }
    const PJsonValue& Values = Json["Values"];
    if (!Values.IsObject())
    {
        return PError{"\"Values\" must be an object"};
    }
    for (const PJsonMember& Member : Values.GetMembers())
    {
        PResult<PMaterialValue> Value = ReadJsonValue(Member);
        if (!Value.IsOk())
        {
            return PError{Value.GetError()};
        }
        Material.Values.Add(std::move(Value.GetValue()));
    }
    return Material;
}

PArray<uint8> PMaterialData::Serialize() const
{
    PBinaryWriter Writer = PAssetCacheFile::Begin(FileType, FormatVersion);
    Writer.WriteText(Surface);
    Writer.WriteText(ShadingModel);
    Writer.WriteValue(BlendMode);
    Writer.WriteValue(AlphaCutoff);
    Writer.WriteValue(bTwoSided);
    Writer.WriteValue(static_cast<uint32>(Values.Num()));
    for (const PMaterialValue& Value : Values)
    {
        Writer.WriteText(Value.Name);
        Writer.WriteArray(Value.Components);
        Value.Texture.Write(Writer);
    }
    return PAssetCacheFile::Finish(std::move(Writer));
}

PResult<PMaterialData> PMaterialData::Deserialize(const PArray<uint8>& Bytes)
{
    if (!PAssetCacheFile::HasType(Bytes, FileType, FormatVersion))
    {
        return PError{"Not a material file of this version"};
    }
    PBinaryReader Reader = PAssetCacheFile::ReadBody(Bytes);
    PMaterialData Material;
    if (!Reader.ReadText(Material.Surface) || !Reader.ReadText(Material.ShadingModel) ||
        !Reader.ReadValue(Material.BlendMode) || !Reader.ReadValue(Material.AlphaCutoff) ||
        !Reader.ReadValue(Material.bTwoSided) || !ReadValues(Reader, Material.Values))
    {
        return PError{"The material file is damaged"};
    }
    return Material;
}
