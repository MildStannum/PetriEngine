#include "TextureCompiler.h"

#include "Asset/AssetLog.h"
#include "Core/Assert.h"
#include "Core/Async/JobQueue.h"
#include "Core/Platform/HResult.h"
#include "TextureConvert.h"

#include <algorithm>
#include <atomic>
#include <combaseapi.h>
#include <cstring>
#include <utility>

// The GUIDs of WIC, which DirectXTex uses.
#pragma comment(lib, "windowscodecs.lib")

namespace
{
// The largest 2D texture of D3D12.
constexpr size_t MaxSize = 16384;

// BC formats have blocks of 4x4 pixels.
constexpr int32 BlockSize = 4;

// Of one job.
constexpr int32 BlockRowsPerChunk = 4;

// The default mode of BC7 takes about 25 times as long. Does not change the other formats.
constexpr DirectX::TEX_COMPRESS_FLAGS CompressFlags = DirectX::TEX_COMPRESS_BC7_QUICK;

PPixelFormat GetFormat(PTextureContent Content, bool bCompressed)
{
    switch (Content)
    {
        case PTextureContent::Color:
            return bCompressed ? PPixelFormat::BC7UnormSrgb : PPixelFormat::R8G8B8A8UnormSrgb;
        case PTextureContent::Data:
            return bCompressed ? PPixelFormat::BC7Unorm : PPixelFormat::R8G8B8A8Unorm;
        case PTextureContent::NormalMap:
            return bCompressed ? PPixelFormat::BC5Unorm : PPixelFormat::R8G8B8A8Unorm;
        default:
            return bCompressed ? PPixelFormat::BC6HUf16 : PPixelFormat::R16G16B16A16Float;
    }
}

PError MakeError(const char* Action, HRESULT Result)
{
    return PError{PString::Format("Failed to {}: {}", Action, PHResult::ToString(Result))};
}

// WIC needs COM. This works on any thread, also on one that has not initialized COM or uses a single-threaded
// apartment, and is never undone, because DirectXTex keeps its WIC factory until the process ends.
HRESULT InitializeCom()
{
    static const HRESULT Result = []()
    {
        CO_MTA_USAGE_COOKIE Cookie = nullptr;
        return CoIncrementMTAUsage(&Cookie);
    }();
    return Result;
}

// Ignores what the file says about sRGB. The content decides it.
HRESULT DecodeImage(const uint8* FileBytes, uint64 FileSize, PImageFileType FileType, DirectX::ScratchImage& OutImage)
{
    const size_t Size = static_cast<size_t>(FileSize);
    if (FileType == PImageFileType::Hdr)
    {
        return DirectX::LoadFromHDRMemory(FileBytes, Size, nullptr, OutImage);
    }
    if (FileType == PImageFileType::Tga)
    {
        return DirectX::LoadFromTGAMemory(FileBytes, Size, DirectX::TGA_FLAGS_IGNORE_SRGB, nullptr, OutImage);
    }
    const HRESULT ComResult = InitializeCom();
    if (FAILED(ComResult))
    {
        return ComResult;
    }
    return DirectX::LoadFromWICMemory(FileBytes, Size, DirectX::WIC_FLAGS_IGNORE_SRGB, nullptr, OutImage);
}

// Changes the format but not the values: what the file has for a color is already encoded as sRGB.
HRESULT ConvertImage(DirectX::ScratchImage& Image, DXGI_FORMAT Format)
{
    const DXGI_FORMAT LinearFormat = DirectX::MakeLinear(Format);
    if (Image.GetMetadata().format != LinearFormat)
    {
        DirectX::ScratchImage Converted;
        const HRESULT Result = DirectX::Convert(
            *Image.GetImage(0, 0, 0),
            LinearFormat,
            DirectX::TEX_FILTER_FORCE_NON_WIC,
            DirectX::TEX_THRESHOLD_DEFAULT,
            Converted);
        if (FAILED(Result))
        {
            return Result;
        }
        Image = std::move(Converted);
    }
    Image.OverrideFormat(Format);
    return S_OK;
}

void FlipGreen(DirectX::ScratchImage& Image)
{
    const DirectX::Image& Pixels = *Image.GetImage(0, 0, 0);
    PE_ASSERT(Pixels.format == DXGI_FORMAT_R8G8B8A8_UNORM);
    constexpr size_t PixelSize = 4;
    for (size_t Row = 0; Row < Pixels.height; ++Row)
    {
        uint8* Green = Pixels.pixels + Row * Pixels.rowPitch + 1;
        for (size_t Column = 0; Column < Pixels.width; ++Column)
        {
            Green[Column * PixelSize] = static_cast<uint8>(255 - Green[Column * PixelSize]);
        }
    }
}

HRESULT AddMips(DirectX::ScratchImage& Image)
{
    const DirectX::Image& Largest = *Image.GetImage(0, 0, 0);
    if (Largest.width == 1 && Largest.height == 1)
    {
        return S_OK;
    }

    // With an sRGB format, this filter works on linear values.
    DirectX::ScratchImage Chain;
    const HRESULT Result = DirectX::GenerateMipMaps(Largest, DirectX::TEX_FILTER_FORCE_NON_WIC, 0, Chain);
    if (SUCCEEDED(Result))
    {
        Image = std::move(Chain);
    }
    return Result;
}

struct PCompressChunk
{
    size_t Mip = 0;
    size_t FirstBlockRow = 0;
};

// Blocks do not depend on each other, so the result is the same as compressing whole images.
HRESULT CompressChunk(const DirectX::ScratchImage& Source, const PCompressChunk& Chunk, DirectX::ScratchImage& Target)
{
    const DirectX::Image& SourceMip = *Source.GetImage(Chunk.Mip, 0, 0);
    const size_t FirstRow = Chunk.FirstBlockRow * BlockSize;
    DirectX::Image Rows = SourceMip;
    Rows.height = std::min<size_t>(BlockRowsPerChunk * BlockSize, SourceMip.height - FirstRow);
    Rows.slicePitch = Rows.height * Rows.rowPitch;
    Rows.pixels += FirstRow * Rows.rowPitch;

    DirectX::ScratchImage Compressed;
    const HRESULT Result = DirectX::Compress(
        Rows, Target.GetMetadata().format, CompressFlags, DirectX::TEX_THRESHOLD_DEFAULT, Compressed);
    if (SUCCEEDED(Result))
    {
        const DirectX::Image& TargetMip = *Target.GetImage(Chunk.Mip, 0, 0);
        PE_ASSERT(Compressed.GetImage(0, 0, 0)->rowPitch == TargetMip.rowPitch);
        std::memcpy(
            TargetMip.pixels + (Chunk.FirstBlockRow * TargetMip.rowPitch),
            Compressed.GetPixels(),
            Compressed.GetPixelsSize());
    }
    return Result;
}

HRESULT
CompressImage(DirectX::ScratchImage& Image, DXGI_FORMAT Format, PJobQueue& JobQueue, const std::atomic<bool>& bStop)
{
    const DirectX::TexMetadata& Metadata = Image.GetMetadata();
    DirectX::ScratchImage Compressed;
    const HRESULT Result = Compressed.Initialize2D(Format, Metadata.width, Metadata.height, 1, Metadata.mipLevels);
    if (FAILED(Result))
    {
        return Result;
    }

    PArray<PCompressChunk> Chunks;
    for (size_t Mip = 0; Mip < Metadata.mipLevels; ++Mip)
    {
        const size_t Height = Image.GetImage(Mip, 0, 0)->height;
        for (size_t BlockRow = 0; BlockRow * BlockSize < Height; BlockRow += BlockRowsPerChunk)
        {
            Chunks.Add({Mip, BlockRow});
        }
    }

    std::atomic<HRESULT> ChunkError = S_OK;
    JobQueue.ParallelFor(
        Chunks.Num(),
        [&Image, &Chunks, &Compressed, &ChunkError, &bStop](int32 Index)
        {
            if (bStop)
            {
                ChunkError = E_ABORT;
                return;
            }
            const HRESULT ChunkResult = CompressChunk(Image, Chunks[Index], Compressed);
            if (FAILED(ChunkResult))
            {
                ChunkError = ChunkResult;
            }
        });
    if (FAILED(ChunkError))
    {
        return ChunkError;
    }
    Image = std::move(Compressed);
    return S_OK;
}
}

PResult<PTextureData> PTextureCompiler::Compile(
    const uint8* FileBytes,
    uint64 FileSize,
    PImageFileType FileType,
    PTextureContent Content,
    bool bCompress,
    bool bFlipGreen,
    const PString& LogName,
    PJobQueue& JobQueue,
    const std::atomic<bool>& bStop)
{
    DirectX::ScratchImage Image;
    HRESULT Result = DecodeImage(FileBytes, FileSize, FileType, Image);
    if (FAILED(Result))
    {
        return MakeError("read the image", Result);
    }
    const size_t Width = Image.GetMetadata().width;
    const size_t Height = Image.GetMetadata().height;
    if (Width > MaxSize || Height > MaxSize)
    {
        return PError{PString::Format("{}x{} is larger than {}", Width, Height, MaxSize)};
    }
    Result = ConvertImage(Image, PTextureConvert::ToFormat(GetFormat(Content, false)));
    if (FAILED(Result))
    {
        return MakeError("convert the image", Result);
    }
    if (bFlipGreen)
    {
        FlipGreen(Image);
    }
    Result = AddMips(Image);
    if (FAILED(Result))
    {
        return MakeError("make the mips", Result);
    }

    if (bCompress && (Width % BlockSize != 0 || Height % BlockSize != 0))
    {
        PE_LOG(
            LogAsset,
            Warning,
            "{}: Not compressed, because {}x{} is not a multiple of {}",
            LogName,
            Width,
            Height,
            BlockSize);
    }
    else if (bCompress)
    {
        Result = CompressImage(Image, PTextureConvert::ToFormat(GetFormat(Content, true)), JobQueue, bStop);
        if (FAILED(Result))
        {
            return MakeError("compress the image", Result);
        }
    }
    return PTextureConvert::FromImage(Image, Content);
}
