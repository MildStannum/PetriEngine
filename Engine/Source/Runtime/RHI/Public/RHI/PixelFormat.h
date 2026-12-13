#pragma once

#include "Core/CoreTypes.h"

enum class PPixelFormat : uint8
{
    Unknown,
    R8G8B8A8Unorm,
    R8G8B8A8UnormSrgb,
    R16G16Unorm,
    R16G16B16A16Float,
    R32Float,
    D32Float,

    // Two channels.
    BC5Unorm,

    // Linear HDR color without negative values.
    BC6HUf16,
    BC7Unorm,
    BC7UnormSrgb,
};

struct PPixelFormatInfo
{
    const char* Name = "";

    // 1 for uncompressed formats, 4 for BC formats.
    int32 BlockSize = 1;

    // Of a pixel, or of a block for BC formats.
    int32 BytesPerBlock = 0;

    static PPixelFormatInfo Get(PPixelFormat Format);
};
