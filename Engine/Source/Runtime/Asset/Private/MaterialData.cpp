#include "Asset/MaterialData.h"

#include "AssetCacheFile.h"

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
}

PArray<uint8> PMaterialData::Serialize() const
{
    PBinaryWriter Writer = PAssetCacheFile::Begin(FileType, FormatVersion);
    Writer.WriteText(Surface);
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
    if (!Reader.ReadText(Material.Surface) || !ReadValues(Reader, Material.Values))
    {
        return PError{"The material file is damaged"};
    }
    return Material;
}
