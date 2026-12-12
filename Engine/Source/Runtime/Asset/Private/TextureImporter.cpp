#include "Asset/TextureImporter.h"

#include "Asset/AssetLog.h"
#include "Asset/TextureData.h"
#include "Core/Assert.h"
#include "Core/Async/JobQueue.h"
#include "Core/Platform/FileSystem.h"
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
constexpr const char* UsageKey = "Usage";
constexpr const char* CompressKey = "Compress";
constexpr const char* HdrExtension = ".hdr";
constexpr const char* TgaExtension = ".tga";

// The largest 2D texture of D3D12.
constexpr size_t MaxSize = 16384;

// BC formats have blocks of 4x4 pixels.
constexpr int32 BlockSize = 4;

// Of one job.
constexpr int32 BlockRowsPerChunk = 4;

// The default mode of BC7 takes about 25 times as long. Does not change the other formats.
constexpr DirectX::TEX_COMPRESS_FLAGS CompressFlags = DirectX::TEX_COMPRESS_BC7_QUICK;

struct PContentInfo
{
    PTextureContent Content;
    const char* Name;
    PPixelFormat Format;
    PPixelFormat CompressedFormat;
};

constexpr PContentInfo ContentInfos[] = {
    {PTextureContent::Color, "Color", PPixelFormat::R8G8B8A8UnormSrgb, PPixelFormat::BC7UnormSrgb},
    {PTextureContent::Data, "Data", PPixelFormat::R8G8B8A8Unorm, PPixelFormat::BC7Unorm},
    {PTextureContent::NormalMap, "NormalMap", PPixelFormat::R8G8B8A8Unorm, PPixelFormat::BC5Unorm},
    {PTextureContent::Hdr, "Hdr", PPixelFormat::R16G16B16A16Float, PPixelFormat::BC6HUf16},
};

bool HasExtension(const PPath& File, const char* Extension)
{
    return PStringView(File.GetExtension()).EqualsIgnoreCase(Extension);
}

PError MakeError(const char* Action, HRESULT Result)
{
    return PError{PString::Format("Failed to {}: {}", Action, PHResult::ToString(Result))};
}

// Returns nullptr if the name is unknown.
const PContentInfo* FindContentInfo(PStringView Name)
{
    for (const PContentInfo& Info : ContentInfos)
    {
        if (Name == Info.Name)
        {
            return &Info;
        }
    }
    return nullptr;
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

// Ignores what the file says about sRGB. The usage decides it.
HRESULT LoadImageFile(const PPath& File, const PArray<uint8>& Bytes, DirectX::ScratchImage& OutImage)
{
    const size_t Size = static_cast<size_t>(Bytes.Num());
    if (HasExtension(File, HdrExtension))
    {
        return DirectX::LoadFromHDRMemory(Bytes.GetData(), Size, nullptr, OutImage);
    }
    if (HasExtension(File, TgaExtension))
    {
        return DirectX::LoadFromTGAMemory(Bytes.GetData(), Size, DirectX::TGA_FLAGS_IGNORE_SRGB, nullptr, OutImage);
    }
    const HRESULT ComResult = InitializeCom();
    if (FAILED(ComResult))
    {
        return ComResult;
    }
    return DirectX::LoadFromWICMemory(Bytes.GetData(), Size, DirectX::WIC_FLAGS_IGNORE_SRGB, nullptr, OutImage);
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

HRESULT CompressImage(DirectX::ScratchImage& Image, DXGI_FORMAT Format, PJobQueue& JobQueue)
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
        [&Image, &Chunks, &Compressed, &ChunkError](int32 Index)
        {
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

PTextureImporter::PTextureImporter(PJobQueue& InJobQueue) : JobQueue(InJobQueue)
{
}

PName PTextureImporter::GetName() const
{
    return "Texture";
}

int32 PTextureImporter::GetVersion() const
{
    return (Version << 16) | static_cast<int32>(PTextureData::FormatVersion);
}

PArray<PString> PTextureImporter::GetExtensions() const
{
    return {".png", ".jpg", ".jpeg", TgaExtension, HdrExtension};
}

PJsonValue PTextureImporter::MakeDefaultSettings(const PPath& SourceFile) const
{
    PJsonValue Settings = PJsonValue::MakeObject();
    const bool bHdr = HasExtension(SourceFile, HdrExtension);
    Settings.Set(UsageKey, bHdr ? "Hdr" : "Color");
    Settings.Set(CompressKey, !bHdr);
    return Settings;
}

PResult<PImportResult> PTextureImporter::Import(const PPath& SourceFile, const PJsonValue& Settings) const
{
    const PContentInfo* Info = FindContentInfo(Settings[UsageKey].GetString());
    if (!Info)
    {
        return PError{PString::Format("\"{}\" must be Color, Data, NormalMap or Hdr", UsageKey)};
    }
    if (!Settings[CompressKey].IsBool())
    {
        return PError{PString::Format("\"{}\" must be true or false", CompressKey)};
    }
    if (HasExtension(SourceFile, HdrExtension) != (Info->Content == PTextureContent::Hdr))
    {
        return PError{PString::Format("The usage {} does not fit this type of file", Info->Name)};
    }

    const PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(SourceFile);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    DirectX::ScratchImage Image;
    HRESULT Result = LoadImageFile(SourceFile, Bytes.GetValue(), Image);
    if (FAILED(Result))
    {
        return MakeError("read the image", Result);
    }
    const DirectX::TexMetadata& Source = Image.GetMetadata();
    if (Source.width > MaxSize || Source.height > MaxSize)
    {
        return PError{PString::Format("{}x{} is larger than {}", Source.width, Source.height, MaxSize)};
    }
    Result = ConvertImage(Image, PTextureConvert::ToFormat(Info->Format));
    if (FAILED(Result))
    {
        return MakeError("convert the image", Result);
    }
    Result = AddMips(Image);
    if (FAILED(Result))
    {
        return MakeError("make the mips", Result);
    }

    if (Settings[CompressKey].GetBool())
    {
        const DirectX::TexMetadata& Metadata = Image.GetMetadata();
        if (Metadata.width % BlockSize != 0 || Metadata.height % BlockSize != 0)
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}: Not compressed, because {}x{} is not a multiple of {}",
                SourceFile,
                Metadata.width,
                Metadata.height,
                BlockSize);
        }
        else
        {
            Result = CompressImage(Image, PTextureConvert::ToFormat(Info->CompressedFormat), JobQueue);
            if (FAILED(Result))
            {
                return MakeError("compress the image", Result);
            }
        }
    }

    const PResult<PTextureData> Texture = PTextureConvert::FromImage(Image, Info->Content);
    if (!Texture.IsOk())
    {
        return PError{Texture.GetError()};
    }
    const PTextureData& Data = Texture.GetValue();

    PImportedAsset Asset;
    Asset.Type = PTextureData::TypeName;
    Asset.Name = SourceFile.GetStem();
    Asset.CacheExtension = PTextureData::CacheExtension;
    Asset.Bytes = Data.Serialize();

    PImportResult Imported;
    Imported.Summary = PString::Format("{}x{} {}", Data.Width, Data.Height, PPixelFormatInfo::Get(Data.Format).Name);
    Imported.Assets.Add(std::move(Asset));
    return Imported;
}
