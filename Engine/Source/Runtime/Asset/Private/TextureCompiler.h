#pragma once

#include "Asset/TextureData.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Result.h"

class PJobQueue;

enum class PImageFileType : uint8
{
    // PNG and JPEG.
    Wic,
    Tga,
    Hdr,
};

// Makes textures from the images of source files.
class PTextureCompiler
{
public:
    // Increase it when the same image would give a different texture.
    static constexpr uint32 Version = 1;

    // Covers everything that decides the texture, for PImportedAsset::InputHash.
    static uint64 ComputeInputHash(const uint8* FileBytes, uint64 FileSize, PTextureContent Content, bool bCompress);

    // Decodes an image file, makes the mips and compresses them on the threads of the queue.
    // Logs a warning that starts with LogName if the size does not allow compression.
    static PResult<PTextureData> Compile(
        const uint8* FileBytes,
        uint64 FileSize,
        PImageFileType FileType,
        PTextureContent Content,
        bool bCompress,
        const PString& LogName,
        PJobQueue& JobQueue);
};
