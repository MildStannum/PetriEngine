#include "Asset/EngineAssets.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/TextureData.h"
#include "Core/Assert.h"

#include <initializer_list>

namespace
{
void CreateTexture(
    PAssetManager& AssetManager,
    const PGuid& Guid,
    const char* Name,
    PTextureContent Content,
    std::initializer_list<uint8> Pixel)
{
    PAssetInfo Info;
    Info.Guid = Guid;
    Info.Type = PTextureData::TypeName;
    Info.Name = Name;
    Info.VirtualPath = PString::Format("/Engine/Textures/{}", Name);

    PTextureData Data;
    Data.Width = 1;
    Data.Height = 1;
    Data.Format = Content == PTextureContent::Color ? PPixelFormat::R8G8B8A8UnormSrgb : PPixelFormat::R8G8B8A8Unorm;
    Data.Content = Content;
    Data.Bytes = Pixel;
    const int32 Size = Data.Bytes.Num();
    Data.Mips.Add({1, 1, Size, 0, static_cast<uint64>(Size)});
    PE_VERIFY(AssetManager.CreateTexture(Info, Data).IsValid());
}
}

void PEngineAssets::Create(PAssetManager& AssetManager)
{
    CreateTexture(AssetManager, WhiteTexture, "White", PTextureContent::Color, {255, 255, 255, 255});
    CreateTexture(AssetManager, BlackTexture, "Black", PTextureContent::Color, {0, 0, 0, 255});
    CreateTexture(AssetManager, NormalTexture, "Normal", PTextureContent::NormalMap, {128, 128, 255, 255});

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
