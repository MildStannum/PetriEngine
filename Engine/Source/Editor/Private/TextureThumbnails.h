#pragma once

#include "Asset/TextureData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"
#include "Core/Result.h"
#include "RHI/Texture.h"

#include <condition_variable>
#include <mutex>

class PEngine;

struct PThumbnail
{
    // Invalid without a picture. The size is of the part that has the picture, from the top left corner.
    PTextureHandle Texture;
    int32 Width = 0;
    int32 Height = 0;
};

// Small pictures of texture assets, made in the background from their cache files. The assets are not loaded.
class PTextureThumbnails
{
public:
    // Of the longer side.
    static constexpr int32 MaxSize = 128;
    static constexpr int32 MaxCount = 256;
    static constexpr int32 MaxReadCount = 2;

    // Call it every frame before Get().
    void Update(PEngine& Engine);

    // Call it in every frame that shows the thumbnail. Without a picture, it may have one in a later frame.
    PThumbnail Get(PEngine& Engine, const PGuid& Guid);

    // Waits for the jobs and destroys the textures.
    void Shutdown(PEngine& Engine);

private:
    struct PEntry
    {
        PThumbnail Thumbnail;

        // PAssetRegistry::GetRevision() when it was read last.
        uint64 Revision = 0;
        uint64 LastUsedFrame = 0;
        bool bRead = false;
        bool bReading = false;
    };

    struct PReadResult
    {
        PGuid Guid;

        // Only the mip for the thumbnail. Width and Height are of the picture.
        PResult<PTextureData> Data;
        int32 Width = 0;
        int32 Height = 0;
    };

    void StartRead(PEngine& Engine, const PGuid& Guid, PEntry& Entry);
    void FinishRead(PEngine& Engine, PReadResult& Result);
    void RemoveUnused(PEngine& Engine);

    PMap<PGuid, PEntry> Entries;
    int32 TextureCount = 0;
    int32 ReadCount = 0;
    uint64 Frame = 0;

    // Guards Results.
    std::mutex Mutex;
    std::condition_variable ResultAdded;
    PArray<PReadResult> Results;
};
