#pragma once

#include "Asset/TextureData.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Result.h"

#include <atomic>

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

    // Decodes an image file, makes the mips and compresses them on the threads of the queue.
    // bFlipGreen turns the green channel around, for normal maps made for the other direction of Y.
    // Logs a warning that starts with LogName if the size does not allow compression. Fails soon after bStop is set.
    static PResult<PTextureData> Compile(
        const uint8* FileBytes,
        uint64 FileSize,
        PImageFileType FileType,
        PTextureContent Content,
        bool bCompress,
        bool bFlipGreen,
        const PString& LogName,
        PJobQueue& JobQueue,
        const std::atomic<bool>& bStop);
};
