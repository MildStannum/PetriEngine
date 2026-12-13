#include "RHI/PixelFormat.h"

PPixelFormatInfo PPixelFormatInfo::Get(PPixelFormat Format)
{
    switch (Format)
    {
        case PPixelFormat::Unknown:
            return {"Unknown", 1, 0};
        case PPixelFormat::R8Unorm:
            return {"R8Unorm", 1, 1};
        case PPixelFormat::R8G8Unorm:
            return {"R8G8Unorm", 1, 2};
        case PPixelFormat::R16Float:
            return {"R16Float", 1, 2};
        case PPixelFormat::R16G16Float:
            return {"R16G16Float", 1, 4};
        case PPixelFormat::R11G11B10Float:
            return {"R11G11B10Float", 1, 4};
        case PPixelFormat::R10G10B10A2Unorm:
            return {"R10G10B10A2Unorm", 1, 4};
        case PPixelFormat::R8G8B8A8Unorm:
            return {"R8G8B8A8Unorm", 1, 4};
        case PPixelFormat::R8G8B8A8UnormSrgb:
            return {"R8G8B8A8UnormSrgb", 1, 4};
        case PPixelFormat::R16G16Unorm:
            return {"R16G16Unorm", 1, 4};
        case PPixelFormat::R16G16B16A16Float:
            return {"R16G16B16A16Float", 1, 8};
        case PPixelFormat::R32Float:
            return {"R32Float", 1, 4};
        case PPixelFormat::R32Uint:
            return {"R32Uint", 1, 4};
        case PPixelFormat::D32Float:
            return {"D32Float", 1, 4};
        case PPixelFormat::BC5Unorm:
            return {"BC5Unorm", 4, 16};
        case PPixelFormat::BC6HUf16:
            return {"BC6HUf16", 4, 16};
        case PPixelFormat::BC7Unorm:
            return {"BC7Unorm", 4, 16};
        case PPixelFormat::BC7UnormSrgb:
            return {"BC7UnormSrgb", 4, 16};
    }
    return {};
}
