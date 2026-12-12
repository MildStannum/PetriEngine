#pragma once

#include "Asset/TextureData.h"

#include <Windows.h>

#include <DirectXTex.h>

// Between the types of DirectXTex and of the engine.
class PTextureConvert
{
public:
    static DXGI_FORMAT ToFormat(PPixelFormat Format);

    // Unknown if textures of assets do not use the format.
    static PPixelFormat FromFormat(DXGI_FORMAT Format);

    // Copies the pixels. Fails if the image is not a 2D texture in a format of textures, or is too large.
    static PResult<PTextureData> FromImage(const DirectX::ScratchImage& Image, PTextureContent Content);
};
