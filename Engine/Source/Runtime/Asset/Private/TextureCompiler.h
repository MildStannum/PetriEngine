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
