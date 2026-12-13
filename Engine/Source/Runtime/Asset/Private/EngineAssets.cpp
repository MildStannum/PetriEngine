#include "Asset/EngineAssets.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/TextureData.h"
#include "Core/Assert.h"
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
}
