#include "Asset/EngineAssets.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/MeshData.h"
#include "Asset/TextureData.h"
#include "Core/Assert.h"
#include "Core/Math/Math.h"
#include "DfgTable.h"

#include <initializer_list>

namespace
{
void CreateTexture(PAssetManager& AssetManager, const PGuid& Guid, const char* Name, const PTextureData& Data)
{
    PAssetInfo Info;
    Info.Guid = Guid;
    Info.Type = PTextureData::TypeName;
    Info.Name = Name;
    Info.VirtualPath = PString::Format("/Engine/Textures/{}", Name);
    PE_VERIFY(AssetManager.CreateTexture(Info, Data).IsValid());
}

// One pixel of a color or a normal map.
void CreateTexture(
    PAssetManager& AssetManager,
    const PGuid& Guid,
    const char* Name,
    PTextureContent Content,
    std::initializer_list<uint8> Pixel)
{
    PTextureData Data;
    Data.Width = 1;
    Data.Height = 1;
    Data.Format = Content == PTextureContent::Color ? PPixelFormat::R8G8B8A8UnormSrgb : PPixelFormat::R16G16Unorm;
    Data.Content = Content;
    Data.Bytes = Pixel;
    const int32 Size = Data.Bytes.Num();
    Data.Mips.Add({1, 1, Size, 0, static_cast<uint64>(Size)});
    CreateTexture(AssetManager, Guid, Name, Data);
}

// The texture goes around once and is upright. Its middle is on the forward axis.
PMeshData MakeSphere()
{
    constexpr float Radius = 50.0f;
    constexpr int32 Columns = 64;
    constexpr int32 Rows = 32;

    PMeshData Data;
    for (int32 Row = 0; Row <= Rows; ++Row)
    {
        const float V = static_cast<float>(Row) / Rows;
        const float Polar = V * PMath::Pi;
        for (int32 Column = 0; Column <= Columns; ++Column)
        {
            const float U = static_cast<float>(Column) / Columns;
            const float Azimuth = U * 2.0f * PMath::Pi;
            const PVector3 Normal = {
                -PMath::Cos(Azimuth) * PMath::Sin(Polar), PMath::Sin(Azimuth) * PMath::Sin(Polar), PMath::Cos(Polar)};
            Data.Positions.Add(Normal * Radius);
            Data.Normals.Add(Normal);
            Data.TexCoords.Add({U, V});
        }
    }
    const auto AddTriangle = [&Data](int32 A, int32 B, int32 C)
    {
        for (const int32 Index : {A, B, C})
        {
            Data.Indices.Add(static_cast<uint32>(Index));
        }
    };
    for (int32 Row = 0; Row < Rows; ++Row)
    {
        for (int32 Column = 0; Column < Columns; ++Column)
        {
            const int32 TopLeft = Row * (Columns + 1) + Column;
            const int32 BottomLeft = TopLeft + Columns + 1;

            // At a pole, one of the triangles has no area.
            if (Row > 0)
            {
                AddTriangle(TopLeft, TopLeft + 1, BottomLeft + 1);
            }
            if (Row < Rows - 1)
            {
                AddTriangle(TopLeft, BottomLeft + 1, BottomLeft);
            }
        }
    }
    Data.Sections = {{PEngineAssets::SphereSlot, {}, 0, static_cast<uint32>(Data.Indices.Num())}};
    Data.BoundsMin = {-Radius, -Radius, -Radius};
    Data.BoundsMax = {Radius, Radius, Radius};
    Data.ComputeTangents();
    return Data;
}
}

void PEngineAssets::Create(PAssetManager& AssetManager)
{
    CreateTexture(AssetManager, WhiteTexture, "White", PTextureContent::Color, {255, 255, 255, 255});
    CreateTexture(AssetManager, BlackTexture, "Black", PTextureContent::Color, {0, 0, 0, 255});

    // Red and green of 0x8000. The middle of 8 bits would tilt the normal by 0.3 degrees.
    CreateTexture(AssetManager, NormalTexture, "Normal", PTextureContent::NormalMap, {0x00, 0x80, 0x00, 0x80});
    CreateTexture(AssetManager, DfgTable, "DfgTable", PDfgTable::Make());

    PAssetInfo Info;
    Info.Guid = DefaultMaterial;
    Info.Type = PMaterialData::TypeName;
    Info.Name = "Default";
    Info.VirtualPath = "/Engine/Materials/Default";

    PMaterialData Data;
    Data.Surface = "/Engine/Shaders/Surfaces/Standard.hlsl";
    Data.Values = {{"BaseColor", {0.5, 0.5, 0.5, 1.0}}};
    PE_VERIFY(AssetManager.CreateMaterial(Info, Data).IsValid());

    Info.Guid = SphereMesh;
    Info.Type = PMeshData::TypeName;
    Info.Name = "Sphere";
    Info.VirtualPath = "/Engine/Meshes/Sphere";
    PE_VERIFY(AssetManager.CreateMesh(Info, MakeSphere()).IsValid());
}
