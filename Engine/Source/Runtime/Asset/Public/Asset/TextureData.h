#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "Core/Result.h"
#include "RHI/PixelFormat.h"

// What a texture holds. Decides the format and whether it is sRGB.
enum class PTextureContent : uint8
{
    Color,
    Data,

    // In tangent space. Only X and Y are kept when compressed.
    NormalMap,
    Hdr,
};

struct PTextureMip
{
    int32 Width = 0;
    int32 Height = 0;

    // Bytes per row of pixels, or per row of blocks for BC formats.
    int32 RowPitch = 0;

    // In PTextureData::Bytes.
    uint64 Offset = 0;
    uint64 Size = 0;
};

// A 2D texture with its mips, ready to upload. What the texture importer makes and the cache keeps.
struct PTextureData
{
    static constexpr uint32 FormatVersion = 1;
    static constexpr const char* CacheExtension = ".ptexture";
    inline static const PName TypeName = "Texture";

    int32 Width = 0;
    int32 Height = 0;
    PPixelFormat Format = PPixelFormat::Unknown;
    PTextureContent Content = PTextureContent::Color;

    // From the largest to 1x1.
    PArray<PTextureMip> Mips;

    // Can have other data around the mips.
    PArray<uint8> Bytes;

    // A texture with only this mip. GPU textures of BC formats need whole blocks, so their size is rounded up. The
    // added pixels have no meaning.
    PTextureData CopyMip(int32 Index) const;

    // The file of the cache: the header of cache files, Content, then a DDS file.
    PArray<uint8> Serialize() const;

    // Keeps FileBytes instead of copying the pixels. Does not look at the checksum. PAssetImportManager::ReadCache()
    // does.
    static PResult<PTextureData> Deserialize(PArray<uint8> FileBytes);
};
