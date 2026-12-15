#include "TextureThumbnails.h"

#include "Asset/AssetImportManager.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/AssetWatcher.h"
#include "Core/Async/JobQueue.h"
#include "Core/Math/Math.h"
#include "EditorLog.h"
#include "Launch/Engine.h"
#include "RHI/Device.h"

#include <utility>

namespace
{
// ImGui writes the values to the screen as they are, so the GPU must not convert them to linear.
PPixelFormat GetStoredFormat(PPixelFormat Format)
{
    switch (Format)
    {
        case PPixelFormat::R8G8B8A8UnormSrgb:
            return PPixelFormat::R8G8B8A8Unorm;
        case PPixelFormat::BC7UnormSrgb:
            return PPixelFormat::BC7Unorm;
        default:
            return Format;
    }
}

// The largest mip that is not larger than a thumbnail.
int32 FindMip(const PTextureData& Data)
{
    int32 Index = 0;
    while (Index < Data.Mips.Num() - 1 &&
           PMath::Max(Data.Mips[Index].Width, Data.Mips[Index].Height) > PTextureThumbnails::MaxSize)
    {
        ++Index;
    }
    return Index;
}
}

void PTextureThumbnails::Update(PEngine& Engine)
{
    ++Frame;
    PArray<PReadResult> Finished;
    {
        const std::scoped_lock Lock(Mutex);
        Finished = std::exchange(Results, {});
    }
    for (PReadResult& Result : Finished)
    {
        FinishRead(Engine, Result);
    }
    if (TextureCount > MaxCount)
    {
        RemoveUnused(Engine);
    }
}

PThumbnail PTextureThumbnails::Get(PEngine& Engine, const PGuid& Guid)
{
    const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Guid);
    if (!Info)
    {
        return {};
    }
    if (Info->SourcePath.IsEmpty())
    {
        // Made by code, so it is loaded and has no cache file.
        const PTextureAssetHandle Handle = Engine.GetAssetManager().FindTexture(Guid);
        if (!Handle.IsValid())
        {
            return {};
        }
        const PTextureAsset& Asset = Engine.GetAssetManager().GetTexture(Handle);
        const bool bStored = GetStoredFormat(Asset.Format) == Asset.Format;
        return bStored ? PThumbnail{Asset.Texture, Asset.Width, Asset.Height} : PThumbnail();
    }

    PEntry& Entry = Entries.FindOrAdd(Guid);
    Entry.LastUsedFrame = Frame;
    const bool bImportEnded = Entry.bReadWhileImporting && !Engine.GetAssetWatcher().IsImporting();
    const bool bMissing = bImportEnded && !Entry.Thumbnail.Texture.IsValid();
    const bool bOld = !Entry.bRead || Entry.Revision != Engine.GetAssetRegistry().GetRevision() || bMissing;
    if (bOld && !Entry.bReading && ReadCount < MaxReadCount)
    {
        StartRead(Engine, Guid, Entry);
    }
    return Entry.Thumbnail;
}

void PTextureThumbnails::Shutdown(PEngine& Engine)
{
    {
        std::unique_lock Lock(Mutex);
        while (Results.Num() < ReadCount)
        {
            ResultAdded.wait(Lock);
        }
        Results.Clear();
    }
    ReadCount = 0;
    for (const auto& [Guid, Entry] : Entries)
    {
        if (Entry.Thumbnail.Texture.IsValid())
        {
            Engine.GetAssetManager().DestroyUnregisteredTexture(Entry.Thumbnail.Texture);
        }
    }
    Entries.Clear();
    TextureCount = 0;
}

void PTextureThumbnails::StartRead(PEngine& Engine, const PGuid& Guid, PEntry& Entry)
{
    ++ReadCount;
    Entry.bReading = true;
    Entry.Revision = Engine.GetAssetRegistry().GetRevision();
    Entry.bReadWhileImporting = Engine.GetAssetWatcher().IsImporting();
    const PAssetImportManager& ImportManager = Engine.GetAssetImportManager();
    Engine.GetJobQueue().Add(
        [this, &ImportManager, Info = *Engine.GetAssetRegistry().Find(Guid)]()
        {
            PReadResult Result = {Info.Guid, PError{}};
            PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(Info);
            if (Bytes.IsOk())
            {
                Result.Data = PTextureData::Deserialize(std::move(Bytes.GetValue()));
            }
            else
            {
                Result.Data = PError{Bytes.GetError()};
            }
            if (Result.Data.IsOk())
            {
                PTextureData& Data = Result.Data.GetValue();
                const int32 Mip = FindMip(Data);
                Result.Width = Data.Mips[Mip].Width;
                Result.Height = Data.Mips[Mip].Height;
                Data = Data.CopyMip(Mip);
                Data.Format = GetStoredFormat(Data.Format);
            }

            // Shutdown() can return as soon as the lock is released.
            const std::scoped_lock Lock(Mutex);
            Results.Add(std::move(Result));
            ResultAdded.notify_one();
        });
}

void PTextureThumbnails::FinishRead(PEngine& Engine, PReadResult& Result)
{
    --ReadCount;
    PEntry& Entry = *Entries.Find(Result.Guid);
    Entry.bReading = false;
    Entry.bRead = true;
    if (Entry.Revision != Engine.GetAssetRegistry().GetRevision())
    {
        // The asset may have been imported again. The next Get() reads it again.
        return;
    }
    if (Entry.Thumbnail.Texture.IsValid())
    {
        Engine.GetAssetManager().DestroyUnregisteredTexture(Entry.Thumbnail.Texture);
        Entry.Thumbnail = {};
        --TextureCount;
    }
    if (!Result.Data.IsOk())
    {
        // The cache can be missing while the sources are imported.
        if (!Engine.GetAssetWatcher().IsImporting())
        {
            PE_LOG(LogEditor, Warning, "No thumbnail: {}", Result.Data.GetError());
        }
        return;
    }

    // Alpha is not always opacity, and can be 0 everywhere.
    constexpr bool bIgnoreAlpha = true;
    Entry.Thumbnail.Texture = Engine.GetAssetManager().CreateUnregisteredTexture(
        "Thumbnail", std::move(Result.Data.GetValue()), bIgnoreAlpha);
    Entry.Thumbnail.Width = Result.Width;
    Entry.Thumbnail.Height = Result.Height;
    ++TextureCount;
}

void PTextureThumbnails::RemoveUnused(PEngine& Engine)
{
    struct PUnused
    {
        PGuid Guid;
        uint64 LastUsedFrame = 0;
    };
    PArray<PUnused> Unused;
    for (const auto& [Guid, Entry] : Entries)
    {
        // The ones of the last frame are probably still shown.
        if (Entry.Thumbnail.Texture.IsValid() && !Entry.bReading && Entry.LastUsedFrame + 1 < Frame)
        {
            Unused.Add({Guid, Entry.LastUsedFrame});
        }
    }
    Unused.Sort(
        [](const PUnused& A, const PUnused& B)
        {
            return A.LastUsedFrame < B.LastUsedFrame;
        });
    for (int32 Index = 0; Index < Unused.Num() && TextureCount > MaxCount; ++Index)
    {
        Engine.GetAssetManager().DestroyUnregisteredTexture(Entries.Find(Unused[Index].Guid)->Thumbnail.Texture);
        Entries.Remove(Unused[Index].Guid);
        --TextureCount;
    }
}
