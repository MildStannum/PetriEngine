#include "Asset/MeshAsset.h"

#include "Core/Assert.h"
#include "Core/Math/Math.h"

#include <cstddef>
#include <cstring>

namespace
{
struct PNormalVertex
{
    PVector3 Normal;
    PVector4 Tangent;
};

struct PAttributeVertex
{
    PVector2 TexCoord;
    uint8 Color[4];
};

static_assert(sizeof(PVector3) == PMeshStreams::Strides[0]);
static_assert(sizeof(PNormalVertex) == PMeshStreams::Strides[1]);
static_assert(sizeof(PAttributeVertex) == PMeshStreams::Strides[2]);

uint8 ToUnorm8(float Value)
{
    return static_cast<uint8>(PMath::Clamp(Value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

PVector4 MakeTangent(const PVector3& Normal)
{
    // An axis that is not parallel to the normal.
    const PVector3 Axis = PMath::Abs(Normal.Z) < 0.9f ? PVector3::Up : PVector3::Forward;
    const PVector3 Tangent = PVector3::Cross(Axis, Normal).GetNormalized();
    return {Tangent.X, Tangent.Y, Tangent.Z, 1.0f};
}
}

const PVertexLayout& PMeshAsset::GetVertexLayout()
{
    static const PVertexLayout Layout = {
        {"POSITION", 0, PVertexFormat::Float3, 0, 0},
        {"NORMAL", 0, PVertexFormat::Float3, 1, offsetof(PNormalVertex, Normal)},
        {"TANGENT", 0, PVertexFormat::Float4, 1, offsetof(PNormalVertex, Tangent)},
        {"TEXCOORD", 0, PVertexFormat::Float2, 2, offsetof(PAttributeVertex, TexCoord)},
        {"COLOR", 0, PVertexFormat::Unorm8x4, 2, offsetof(PAttributeVertex, Color)},
        {"PREVPOSITION", 0, PVertexFormat::Float3, PrevPositionStream, 0},
    };
    return Layout;
}

PMeshStreams PMeshStreams::Make(const PMeshData& Data)
{
    const int32 VertexCount = Data.Positions.Num();
    PE_ASSERT(Data.Normals.Num() == VertexCount);
    PE_ASSERT(Data.Tangents.IsEmpty() || Data.Tangents.Num() == VertexCount);
    PE_ASSERT(Data.TexCoords.IsEmpty() || Data.TexCoords.Num() == VertexCount);
    PE_ASSERT(Data.Colors.IsEmpty() || Data.Colors.Num() == VertexCount);

    PMeshStreams Streams;
    for (int32 Stream = 0; Stream < PMeshAsset::StreamCount; ++Stream)
    {
        Streams.Bytes[Stream].SetNum(VertexCount * static_cast<int32>(Strides[Stream]));
    }
    std::memcpy(Streams.Bytes[0].GetData(), Data.Positions.GetData(), Streams.Bytes[0].Num());

    uint8* NormalBytes = Streams.Bytes[1].GetData();
    uint8* AttributeBytes = Streams.Bytes[2].GetData();
    for (int32 Index = 0; Index < VertexCount; ++Index)
    {
        PNormalVertex Normal;
        Normal.Normal = Data.Normals[Index];
        Normal.Tangent = Data.Tangents.IsEmpty() ? MakeTangent(Normal.Normal) : Data.Tangents[Index];
        std::memcpy(NormalBytes, &Normal, sizeof(Normal));
        NormalBytes += sizeof(Normal);

        const PLinearColor Color = Data.Colors.IsEmpty() ? PLinearColor{1.0f, 1.0f, 1.0f, 1.0f} : Data.Colors[Index];
        const PAttributeVertex Attribute = {
            Data.TexCoords.IsEmpty() ? PVector2() : Data.TexCoords[Index],
            {ToUnorm8(Color.R), ToUnorm8(Color.G), ToUnorm8(Color.B), ToUnorm8(Color.A)}};
        std::memcpy(AttributeBytes, &Attribute, sizeof(Attribute));
        AttributeBytes += sizeof(Attribute);
    }
    return Streams;
}

PArray<PMeshMorphVertex> PMeshStreams::MakeMorphVertices(const PMeshData& Data)
{
    PArray<PMeshMorphVertex> Vertices;
    Vertices.Reserve(Data.MorphTargets.Num() * Data.Positions.Num());
    for (const PMeshMorphTarget& Target : Data.MorphTargets)
    {
        for (int32 Index = 0; Index < Data.Positions.Num(); ++Index)
        {
            const PVector3 Normal = Target.NormalDeltas.IsEmpty() ? PVector3::Zero : Target.NormalDeltas[Index];
            Vertices.Add({Target.PositionDeltas[Index], Normal});
        }
    }
    return Vertices;
}
