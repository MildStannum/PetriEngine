#include "Asset/MeshData.h"

#include "AssetCacheFile.h"

#include <utility>

namespace
{
constexpr const char* FileType = "PMSH";

bool ReadSections(PBinaryReader& Reader, PArray<PMeshSection>& OutSections)
{
    uint32 Count = 0;
    if (!Reader.ReadValue(Count))
    {
        return false;
    }
    for (uint32 Index = 0; Index < Count; ++Index)
    {
        PMeshSection Section;
        if (!Reader.ReadText(Section.MaterialSlot) || !Section.Material.Read(Reader) ||
            !Reader.ReadValue(Section.FirstIndex) || !Reader.ReadValue(Section.IndexCount))
        {
            return false;
        }
        OutSections.Add(std::move(Section));
    }
    return true;
}

bool ReadMorphTargets(PBinaryReader& Reader, PArray<PMeshMorphTarget>& OutTargets)
{
    uint32 Count = 0;
    if (!Reader.ReadValue(Count))
    {
        return false;
    }
    for (uint32 Index = 0; Index < Count; ++Index)
    {
        PMeshMorphTarget Target;
        if (!Reader.ReadText(Target.Name) || !Reader.ReadArray(Target.PositionDeltas) ||
            !Reader.ReadArray(Target.NormalDeltas))
        {
            return false;
        }
        OutTargets.Add(std::move(Target));
    }
    return true;
}
}

PArray<uint8> PMeshData::Serialize() const
{
    PBinaryWriter Writer = PAssetCacheFile::Begin(FileType, FormatVersion);
    Writer.WriteArray(Positions);
    Writer.WriteArray(Normals);
    Writer.WriteArray(Tangents);
    Writer.WriteArray(TexCoords);
    Writer.WriteArray(Colors);
    Writer.WriteArray(SkinVertices);
    Writer.WriteValue(static_cast<uint32>(MorphTargets.Num()));
    for (const PMeshMorphTarget& Target : MorphTargets)
    {
        Writer.WriteText(Target.Name);
        Writer.WriteArray(Target.PositionDeltas);
        Writer.WriteArray(Target.NormalDeltas);
    }
    Writer.WriteArray(DefaultMorphWeights);
    Writer.WriteArray(Indices);
    Writer.WriteValue(static_cast<uint32>(Sections.Num()));
    for (const PMeshSection& Section : Sections)
    {
        Writer.WriteText(Section.MaterialSlot);
        Section.Material.Write(Writer);
        Writer.WriteValue(Section.FirstIndex);
        Writer.WriteValue(Section.IndexCount);
    }
    Writer.WriteValue(BoundsMin);
    Writer.WriteValue(BoundsMax);
    return PAssetCacheFile::Finish(std::move(Writer));
}

PResult<PMeshData> PMeshData::Deserialize(const PArray<uint8>& Bytes)
{
    if (!PAssetCacheFile::HasType(Bytes, FileType, FormatVersion))
    {
        return PError{"Not a mesh file of this version"};
    }
    PBinaryReader Reader = PAssetCacheFile::ReadBody(Bytes);
    PMeshData Mesh;
    if (!Reader.ReadArray(Mesh.Positions) || !Reader.ReadArray(Mesh.Normals) || !Reader.ReadArray(Mesh.Tangents) ||
        !Reader.ReadArray(Mesh.TexCoords) || !Reader.ReadArray(Mesh.Colors) || !Reader.ReadArray(Mesh.SkinVertices) ||
        !ReadMorphTargets(Reader, Mesh.MorphTargets) || !Reader.ReadArray(Mesh.DefaultMorphWeights) ||
        !Reader.ReadArray(Mesh.Indices) || !ReadSections(Reader, Mesh.Sections) || !Reader.ReadValue(Mesh.BoundsMin) ||
        !Reader.ReadValue(Mesh.BoundsMax))
    {
        return PError{"The mesh file is damaged"};
    }
    return Mesh;
}
