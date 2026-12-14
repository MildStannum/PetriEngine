#include "Asset/TextureData.h"

#include "AssetCacheFile.h"
#include "Core/Assert.h"
#include "Core/Platform/HResult.h"
#include "TextureConvert.h"

#include <cstring>
#include <utility>

namespace
{
constexpr const char* FileType = "PTEX";
constexpr int32 DdsOffset = sizeof(PAssetCacheHeader) + sizeof(uint32);
}

PTextureData PTextureData::CopyMip(int32 Index) const
{
    const PTextureMip& Source = Mips[Index];
    const int32 BlockSize = PPixelFormatInfo::Get(Format).BlockSize;

    PTextureData Copy;
    Copy.Width = (Source.Width + BlockSize - 1) / BlockSize * BlockSize;
    Copy.Height = (Source.Height + BlockSize - 1) / BlockSize * BlockSize;
    Copy.Format = Format;
    Copy.Content = Content;
    Copy.Mips.Add({Copy.Width, Copy.Height, Source.RowPitch, 0, Source.Size});
    Copy.Bytes.SetNum(static_cast<int32>(Source.Size));
    std::memcpy(Copy.Bytes.GetData(), Bytes.GetData() + Source.Offset, Source.Size);
    return Copy;
}

PArray<uint8> PTextureData::Serialize() const
{
    DirectX::TexMetadata Metadata = {};
    Metadata.width = static_cast<size_t>(Width);
    Metadata.height = static_cast<size_t>(Height);
    Metadata.depth = 1;
    Metadata.arraySize = 1;
    Metadata.mipLevels = static_cast<size_t>(Mips.Num());
    Metadata.format = PTextureConvert::ToFormat(Format);
    Metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;

    PArray<DirectX::Image> Images;
    for (const PTextureMip& Mip : Mips)
    {
        DirectX::Image Image = {};
        Image.width = static_cast<size_t>(Mip.Width);
        Image.height = static_cast<size_t>(Mip.Height);
        Image.format = Metadata.format;
        Image.rowPitch = static_cast<size_t>(Mip.RowPitch);
        Image.slicePitch = Mip.Size;

        // DirectXTex only reads it.
        Image.pixels = const_cast<uint8*>(Bytes.GetData()) + Mip.Offset;
        Images.Add(Image);
    }

    DirectX::Blob Dds;
    PE_CHECK_HR(DirectX::SaveToDDSMemory(
        Images.GetData(), Metadata.mipLevels, Metadata, DirectX::DDS_FLAGS_FORCE_DX10_EXT, Dds));

    PBinaryWriter Writer = PAssetCacheFile::Begin(FileType, FormatVersion);
    Writer.WriteValue(static_cast<uint32>(Content));
    PE_ASSERT(Writer.Bytes.Num() == DdsOffset);
    Writer.Write(Dds.GetConstBufferPointer(), static_cast<int32>(Dds.GetBufferSize()));
    return PAssetCacheFile::Finish(std::move(Writer));
}

PResult<PTextureData> PTextureData::Deserialize(const PArray<uint8>& FileBytes)
{
    if (!PAssetCacheFile::HasType(FileBytes, FileType, FormatVersion))
    {
        return PError{"Not a texture file of this version"};
    }
    uint32 ContentValue = 0;
    if (!PAssetCacheFile::ReadBody(FileBytes).ReadValue(ContentValue) ||
        ContentValue > static_cast<uint32>(PTextureContent::Hdr))
    {
        return PError{"The texture file is damaged"};
    }

    DirectX::ScratchImage Image;
    const HRESULT Result = DirectX::LoadFromDDSMemory(
        FileBytes.GetData() + DdsOffset,
        static_cast<size_t>(FileBytes.Num() - DdsOffset),
        DirectX::DDS_FLAGS_NONE,
        nullptr,
        Image);
    if (FAILED(Result))
    {
        return PError{PString::Format("The texture file is damaged: {}", PHResult::ToString(Result))};
    }
    return PTextureConvert::FromImage(Image, static_cast<PTextureContent>(ContentValue));
}
