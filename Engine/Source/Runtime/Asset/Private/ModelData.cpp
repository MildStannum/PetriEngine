#include "Asset/ModelData.h"

#include "AssetCacheFile.h"

#include <utility>

namespace
{
constexpr const char* FileType = "PMDL";
}

PArray<uint8> PModelData::Serialize() const
{
    PBinaryWriter Writer = PAssetCacheFile::Begin(FileType, FormatVersion);
    Writer.WriteValue(static_cast<uint32>(Nodes.Num()));
    for (const PModelNode& Node : Nodes)
    {
        Writer.WriteText(Node.Name);
        Writer.WriteValue(Node.Parent);
        Writer.WriteValue(Node.Transform);
        Writer.WriteText(Node.Mesh);
    }
    return PAssetCacheFile::Finish(std::move(Writer));
}

PResult<PModelData> PModelData::Deserialize(const PArray<uint8>& FileBytes)
{
    if (!PAssetCacheFile::HasType(FileBytes, FileType, FormatVersion))
    {
        return PError{"Not a model file of this version"};
    }
    PBinaryReader Reader = PAssetCacheFile::ReadBody(FileBytes);
    uint32 Count = 0;
    bool bRead = Reader.ReadValue(Count);
    PModelData Model;
    for (uint32 Index = 0; bRead && Index < Count; ++Index)
    {
        PModelNode Node;
        bRead = Reader.ReadText(Node.Name) && Reader.ReadValue(Node.Parent) && Reader.ReadValue(Node.Transform) &&
                Reader.ReadText(Node.Mesh) && Node.Parent >= -1 && Node.Parent < static_cast<int32>(Index);
        Model.Nodes.Add(std::move(Node));
    }
    if (!bRead)
    {
        return PError{"The model file is damaged"};
    }
    return Model;
}
