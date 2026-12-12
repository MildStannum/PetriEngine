#pragma once

#include "Asset/TextureData.h"
#include "Core/Containers/Handle.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"
#include "RHI/PixelFormat.h"
#include "RHI/Texture.h"

// A texture that is loaded. Read it through PAssetManager::GetTexture().
struct PTextureAsset
{
    PGuid Guid;
    int32 Width = 0;
    int32 Height = 0;
    int32 MipCount = 0;
    PPixelFormat Format = PPixelFormat::Unknown;
    PTextureContent Content = PTextureContent::Color;

    // Drawable from the first frame after the load. Do not keep it: a reimport replaces it.
    PTextureHandle Texture;
};

using PTextureAssetHandle = PHandle<PTextureAsset>;
