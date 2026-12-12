#include "TextureConvert.h"

#include <climits>
#include <cstring>

namespace
{
struct PFormatPair
{
    PPixelFormat Engine;
    DXGI_FORMAT Dxgi;
};

constexpr PFormatPair FormatPairs[] = {
    {PPixelFormat::R8G8B8A8Unorm, DXGI_FORMAT_R8G8B8A8_UNORM},
    {PPixelFormat::R8G8B8A8UnormSrgb, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
    {PPixelFormat::R16G16B16A16Float, DXGI_FORMAT_R16G16B16A16_FLOAT},
    {PPixelFormat::BC5Unorm, DXGI_FORMAT_BC5_UNORM},
    {PPixelFormat::BC6HUf16, DXGI_FORMAT_BC6H_UF16},
    {PPixelFormat::BC7Unorm, DXGI_FORMAT_BC7_UNORM},
    {PPixelFormat::BC7UnormSrgb, DXGI_FORMAT_BC7_UNORM_SRGB},
};

// Leaves room for the headers of the cache file.
constexpr size_t MaxPixelsSize = INT_MAX - 1024;
}

DXGI_FORMAT PTextureConvert::ToFormat(PPixelFormat Format)
{
    for (const PFormatPair& Pair : FormatPairs)
    {
        if (Pair.Engine == Format)
        {
            return Pair.Dxgi;
        }
    }
    return DXGI_FORMAT_UNKNOWN;
}

PPixelFormat PTextureConvert::FromFormat(DXGI_FORMAT Format)
{
    for (const PFormatPair& Pair : FormatPairs)
    {
        if (Pair.Dxgi == Format)
        {
            return Pair.Engine;
        }
    }
    return PPixelFormat::Unknown;
}

PResult<PTextureData> PTextureConvert::FromImage(const DirectX::ScratchImage& Image, PTextureContent Content)
{
    const DirectX::TexMetadata& Metadata = Image.GetMetadata();
    PTextureData Texture;
    Texture.Format = FromFormat(Metadata.format);
    if (Texture.Format == PPixelFormat::Unknown || Metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D ||
        Metadata.arraySize != 1)
    {
        return PError{"Not a 2D texture in a format of textures"};
    }
    if (Image.GetPixelsSize() > MaxPixelsSize)
    {
        return PError{"The texture is larger than 2 GB"};
    }

    Texture.Width = static_cast<int32>(Metadata.width);
    Texture.Height = static_cast<int32>(Metadata.height);
    Texture.Content = Content;
    for (size_t Index = 0; Index < Metadata.mipLevels; ++Index)
    {
        const DirectX::Image& Source = *Image.GetImage(Index, 0, 0);
        PTextureMip Mip;
        Mip.Width = static_cast<int32>(Source.width);
        Mip.Height = static_cast<int32>(Source.height);
        Mip.RowPitch = static_cast<int32>(Source.rowPitch);
        Mip.Offset = static_cast<uint64>(Source.pixels - Image.GetPixels());
        Mip.Size = Source.slicePitch;
        Texture.Mips.Add(Mip);
    }
    Texture.Bytes.SetNum(static_cast<int32>(Image.GetPixelsSize()));
    std::memcpy(Texture.Bytes.GetData(), Image.GetPixels(), Image.GetPixelsSize());
    return Texture;
}
