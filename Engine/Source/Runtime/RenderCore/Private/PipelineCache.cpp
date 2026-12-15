#include "RenderCore/PipelineCache.h"

#include "Core/Async/JobQueue.h"
#include "Core/Containers/String.h"
#include "Core/Misc/Hash.h"
#include "Core/Misc/Path.h"
#include "RenderCore/RenderCoreLog.h"
#include "RHI/Device.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <iterator>
#include <type_traits>
#include <utility>

namespace
{
PString GetShaderName(const PShader& Shader)
{
    const PShaderDesc& Desc = Shader.GetDesc();
    return PString::Format("{}.{}{}", PPath(Desc.VirtualPath).GetStem(), Desc.EntryPoint, Desc.GetDefineText());
}

PArray<uint8> CopyBytecode(const PShader& Shader, bool bNext)
{
    const PShaderBytecode Bytecode = bNext ? Shader.GetNextBytecode() : Shader.GetBytecode();
    PArray<uint8> Bytes;
    Bytes.SetNum(static_cast<int32>(Bytecode.Size));
    std::memcpy(Bytes.GetData(), Bytecode.Data, Bytecode.Size);
    return Bytes;
}

PShaderBytecode GetBytecode(const PArray<uint8>& Bytes)
{
    return {Bytes.GetData(), static_cast<uint64>(Bytes.Num())};
}
}

uint64 PGraphicsPipelineKey::GetHash() const
{
    uint64 Hash = PHash::Combine(VertexShader.GetHash(), PixelShader.GetHash());
    Hash = PHash::Combine(Hash, VertexLayout.GetHash());
    for (const PPixelFormat Format : ColorFormats)
    {
        Hash = PHash::Combine(Hash, static_cast<uint64>(Format));
    }
    Hash = PHash::Combine(Hash, static_cast<uint64>(DepthFormat));
    Hash = PHash::Combine(Hash, static_cast<uint64>(CullMode));
    Hash = PHash::Combine(Hash, bDepthTest ? 1 : 0);
    Hash = PHash::Combine(Hash, bDepthWrite ? 1 : 0);
    Hash = PHash::Combine(Hash, static_cast<uint64>(DepthCompare));
    Hash = PHash::Combine(Hash, static_cast<uint64>(DepthBias));
    Hash = PHash::Combine(Hash, std::bit_cast<uint32>(SlopeScaledDepthBias));
    Hash = PHash::Combine(Hash, bDepthClip ? 1 : 0);
    return PHash::Combine(Hash, Blend.GetHash());
}

uint64 PComputePipelineKey::GetHash() const
{
    return ComputeShader.GetHash();
}

bool PPipelineCache::PVersions::IsValid() const
{
    return Shader > 0;
}

PPipelineCache::PPipelineCache(PDevice& InDevice, const PShaderLibrary& InShaderLibrary, PJobQueue& InJobQueue)
    : Device(InDevice),
      ShaderLibrary(InShaderLibrary),
      JobQueue(InJobQueue)
{
}

PPipelineCache::~PPipelineCache()
{
    {
        std::unique_lock Lock(CreatedMutex);
        while (Created.Num() + CreatedCompute.Num() < JobCount)
        {
            CreatedAdded.wait(Lock);
        }
    }
    for (const auto& [Key, Entry] : Entries)
    {
        if (Entry.Pipeline.IsValid())
        {
            Device.DestroyGraphicsPipeline(Entry.Pipeline);
        }
    }
    for (const auto& [Key, Entry] : ComputeEntries)
    {
        if (Entry.Pipeline.IsValid())
        {
            Device.DestroyComputePipeline(Entry.Pipeline);
        }
    }
}

void PPipelineCache::SetBackground(bool bInBackground)
{
    bBackground = bInBackground;
}

bool PPipelineCache::IsBackground() const
{
    return bBackground;
}

void PPipelineCache::Tick()
{
    ++TickNumber;
    TakeCreated(Entries, Created);
    TakeCreated(ComputeEntries, CreatedCompute);
}

bool PPipelineCache::PrepareNext()
{
    if (!bBackground)
    {
        return true;
    }
    const bool bGraphicsReady = PrepareNext(Entries, Created);
    const bool bComputeReady = PrepareNext(ComputeEntries, CreatedCompute);
    return bGraphicsReady && bComputeReady;
}

PPipelineHandle PPipelineCache::GetPipeline(const PGraphicsPipelineKey& Key)
{
    const PEntry<PGraphicsPipeline>* Entry = Use(Entries, Key);
    return Entry ? Entry->Pipeline : PPipelineHandle();
}

PComputePipelineHandle PPipelineCache::GetComputePipeline(const PComputePipelineKey& Key)
{
    const PEntry<PComputePipeline>* Entry = Use(ComputeEntries, Key);
    return Entry ? Entry->Pipeline : PComputePipelineHandle();
}

PPipelineHandle PPipelineCache::GetCurrentPipeline(const PGraphicsPipelineKey& Key)
{
    return GetCurrent(Entries, Key);
}

PComputePipelineHandle PPipelineCache::GetCurrentComputePipeline(const PComputePipelineKey& Key)
{
    return GetCurrent(ComputeEntries, Key);
}

int32 PPipelineCache::GetPipelineCount() const
{
    return Entries.Num() + ComputeEntries.Num();
}

int32 PPipelineCache::GetCreatingCount() const
{
    return JobCount;
}

int32 PPipelineCache::GetErrorCount() const
{
    int32 Count = 0;
    for (const auto& [Key, Entry] : Entries)
    {
        Count += !Entry.Error.IsEmpty() && IsUsed(Key) ? 1 : 0;
    }
    for (const auto& [Key, Entry] : ComputeEntries)
    {
        Count += !Entry.Error.IsEmpty() && IsUsed(Key) ? 1 : 0;
    }
    return Count;
}

PArray<PPipelineError> PPipelineCache::GetErrors() const
{
    PArray<PPipelineError> Errors;
    for (const auto& [Key, Entry] : Entries)
    {
        if (!Entry.Error.IsEmpty() && IsUsed(Key))
        {
            Errors.Add({GetName(Key), Entry.Error});
        }
    }
    for (const auto& [Key, Entry] : ComputeEntries)
    {
        if (!Entry.Error.IsEmpty() && IsUsed(Key))
        {
            Errors.Add({GetName(Key), Entry.Error});
        }
    }
    return Errors;
}

template <typename KeyType, typename PipelineType>
const PPipelineCache::PEntry<PipelineType>*
PPipelineCache::Use(PEntries<KeyType, PipelineType>& Map, const KeyType& Key)
{
    const PVersions Versions = GetVersions(Key, false);
    if (!Versions.IsValid())
    {
        return nullptr;
    }
    PEntry<PipelineType>& Entry = Map.FindOrAdd(Key);
    Entry.LastUsedTick = TickNumber;
    if (Entry.Versions == Versions || Entry.NextVersions == Versions)
    {
        return &Entry;
    }
    if (Entry.NextVersions.IsValid() && Entry.NextVersions == GetVersions(Key, true))
    {
        // PrepareNext() already replaced the attempt, and would do it again.
        return &Entry;
    }
    if (!bBackground)
    {
        SetResult(Key, Entry, Versions, MakeFunction(Key, false)());
    }
    else if constexpr (std::is_same_v<PipelineType, PGraphicsPipeline>)
    {
        AddJob(Key, Entry, false, Created);
    }
    else
    {
        AddJob(Key, Entry, false, CreatedCompute);
    }
    return &Entry;
}

template <typename KeyType, typename PipelineType>
PHandle<PipelineType> PPipelineCache::GetCurrent(PEntries<KeyType, PipelineType>& Map, const KeyType& Key)
{
    const PEntry<PipelineType>* Entry = Use(Map, Key);
    const bool bCurrent = Entry && Entry->Error.IsEmpty() && Entry->Versions == GetVersions(Key, false);
    return bCurrent ? Entry->Pipeline : PHandle<PipelineType>();
}

template <typename KeyType, typename PipelineType>
void PPipelineCache::AddJob(
    const KeyType& Key, PEntry<PipelineType>& Entry, bool bNext, PCreatedArray<KeyType, PipelineType>& CreatedPipelines)
{
    Entry.NextVersions = GetVersions(Key, bNext);
    Entry.Next.Reset();
    ++JobCount;
    JobQueue.Add(
        [this, Key, Versions = Entry.NextVersions, Function = MakeFunction(Key, bNext), &CreatedPipelines]()
        {
            PCreated<KeyType, PipelineType> Result{Key, Versions, Function()};

            // Notifies under the lock, because the cache may be destroyed as soon as it sees the result.
            const std::scoped_lock Lock(CreatedMutex);
            CreatedPipelines.Add(std::move(Result));
            CreatedAdded.notify_one();
        });
}

template <typename KeyType, typename PipelineType>
void PPipelineCache::TakeCreated(
    PEntries<KeyType, PipelineType>& Map, PCreatedArray<KeyType, PipelineType>& CreatedPipelines)
{
    PCreatedArray<KeyType, PipelineType> Taken;
    {
        const std::scoped_lock Lock(CreatedMutex);
        Taken = std::exchange(CreatedPipelines, {});
    }
    JobCount -= Taken.Num();
    for (PCreated<KeyType, PipelineType>& Item : Taken)
    {
        // Otherwise the shaders changed again since then.
        PEntry<PipelineType>& Entry = *Map.Find(Item.Key);
        if (Entry.NextVersions == Item.Versions)
        {
            Entry.Next = PUniquePtr<PResult<PipelineType>>::Make(std::move(Item.Pipeline));
        }
    }

    for (const auto& [Key, Entry] : Map)
    {
        if (!Entry.Next)
        {
            continue;
        }
        if (Entry.NextVersions == GetVersions(Key, false))
        {
            SetResult(Key, Entry, Entry.NextVersions, std::move(*Entry.Next));
        }
        else if (Entry.NextVersions == GetVersions(Key, true))
        {
            continue;
        }
        Entry.Next.Reset();
        Entry.NextVersions = {};
    }
}

template <typename KeyType, typename PipelineType>
bool PPipelineCache::PrepareNext(
    PEntries<KeyType, PipelineType>& Map, PCreatedArray<KeyType, PipelineType>& CreatedPipelines)
{
    bool bReady = true;
    for (const auto& [Key, Entry] : Map)
    {
        const PVersions Versions = GetVersions(Key, true);
        if (Entry.LastUsedTick != TickNumber || Entry.Versions == Versions)
        {
            continue;
        }
        // A job for the current versions finishes first.
        if (Entry.NextVersions != Versions && Entry.NextVersions != GetVersions(Key, false))
        {
            AddJob(Key, Entry, true, CreatedPipelines);
        }
        bReady &= static_cast<bool>(Entry.Next);
    }
    return bReady;
}

template <typename KeyType, typename PipelineType>
void PPipelineCache::SetResult(
    const KeyType& Key, PEntry<PipelineType>& Entry, const PVersions& Versions, PResult<PipelineType> Result)
{
    Entry.Versions = Versions;
    Entry.Error = Result.IsOk() ? PString() : Result.GetError();
    if (!Result.IsOk())
    {
        return;
    }
    const PHandle<PipelineType> Old = Entry.Pipeline;
    if constexpr (std::is_same_v<PipelineType, PGraphicsPipeline>)
    {
        Entry.Pipeline = Device.AddGraphicsPipeline(std::move(Result.GetValue()));
        if (Old.IsValid())
        {
            Device.DestroyGraphicsPipeline(Old);
        }
    }
    else
    {
        Entry.Pipeline = Device.AddComputePipeline(std::move(Result.GetValue()));
        if (Old.IsValid())
        {
            Device.DestroyComputePipeline(Old);
        }
    }
    if (Old.IsValid())
    {
        PE_LOG(LogShader, Info, "Recreated pipeline '{}'", GetName(Key));
    }
}

PPipelineCache::PVersions PPipelineCache::GetVersions(const PGraphicsPipelineKey& Key, bool bNext) const
{
    const PShader& VertexShader = ShaderLibrary.GetShader(Key.VertexShader);
    const PShader* PixelShader = Key.PixelShader.IsValid() ? &ShaderLibrary.GetShader(Key.PixelShader) : nullptr;
    if (!VertexShader.HasBytecode() || (PixelShader && !PixelShader->HasBytecode()))
    {
        return {};
    }
    PVersions Versions;
    Versions.Shader = bNext ? VertexShader.GetNextVersion() : VertexShader.GetVersion();
    if (PixelShader)
    {
        Versions.PixelShader = bNext ? PixelShader->GetNextVersion() : PixelShader->GetVersion();
    }
    return Versions;
}

PPipelineCache::PVersions PPipelineCache::GetVersions(const PComputePipelineKey& Key, bool bNext) const
{
    const PShader& Shader = ShaderLibrary.GetShader(Key.ComputeShader);
    return {bNext ? Shader.GetNextVersion() : Shader.GetVersion(), 0};
}

PFunction<PResult<PGraphicsPipeline>()> PPipelineCache::MakeFunction(const PGraphicsPipelineKey& Key, bool bNext) const
{
    PGraphicsPipelineDesc Desc;
    Desc.VertexLayout = Key.VertexLayout;
    std::copy(std::begin(Key.ColorFormats), std::end(Key.ColorFormats), Desc.ColorFormats);
    Desc.DepthFormat = Key.DepthFormat;
    Desc.CullMode = Key.CullMode;
    Desc.bDepthTest = Key.bDepthTest;
    Desc.bDepthWrite = Key.bDepthWrite;
    Desc.DepthCompare = Key.DepthCompare;
    Desc.DepthBias = Key.DepthBias;
    Desc.SlopeScaledDepthBias = Key.SlopeScaledDepthBias;
    Desc.bDepthClip = Key.bDepthClip;
    Desc.Blend = Key.Blend;
    PArray<uint8> VertexBytes = CopyBytecode(ShaderLibrary.GetShader(Key.VertexShader), bNext);
    PArray<uint8> PixelBytes;
    if (Key.PixelShader.IsValid())
    {
        PixelBytes = CopyBytecode(ShaderLibrary.GetShader(Key.PixelShader), bNext);
    }
    return [&Target = std::as_const(Device),
            Desc,
            VertexBytes = std::move(VertexBytes),
            PixelBytes = std::move(PixelBytes),
            Name = GetName(Key)]()
    {
        PGraphicsPipelineDesc FullDesc = Desc;
        FullDesc.VertexShader = GetBytecode(VertexBytes);
        FullDesc.PixelShader = GetBytecode(PixelBytes);
        return Target.MakeGraphicsPipeline(FullDesc, Name);
    };
}

PFunction<PResult<PComputePipeline>()> PPipelineCache::MakeFunction(const PComputePipelineKey& Key, bool bNext) const
{
    PArray<uint8> Bytes = CopyBytecode(ShaderLibrary.GetShader(Key.ComputeShader), bNext);
    return [&Target = std::as_const(Device), Bytes = std::move(Bytes), Name = GetName(Key)]()
    {
        return Target.MakeComputePipeline({GetBytecode(Bytes)}, Name);
    };
}

PString PPipelineCache::GetName(const PGraphicsPipelineKey& Key) const
{
    const PString VertexName = GetShaderName(ShaderLibrary.GetShader(Key.VertexShader));
    if (!Key.PixelShader.IsValid())
    {
        return VertexName;
    }
    return PString::Format("{} + {}", VertexName, GetShaderName(ShaderLibrary.GetShader(Key.PixelShader)));
}

PString PPipelineCache::GetName(const PComputePipelineKey& Key) const
{
    return GetShaderName(ShaderLibrary.GetShader(Key.ComputeShader));
}

bool PPipelineCache::IsUsed(const PGraphicsPipelineKey& Key) const
{
    return ShaderLibrary.GetShader(Key.VertexShader).IsUsed() &&
           (!Key.PixelShader.IsValid() || ShaderLibrary.GetShader(Key.PixelShader).IsUsed());
}

bool PPipelineCache::IsUsed(const PComputePipelineKey& Key) const
{
    return ShaderLibrary.GetShader(Key.ComputeShader).IsUsed();
}
