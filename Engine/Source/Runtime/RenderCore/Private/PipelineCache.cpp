#include "RenderCore/PipelineCache.h"

#include "Core/Containers/String.h"
#include "Core/Misc/Hash.h"
#include "Core/Misc/Path.h"
#include "RenderCore/RenderCoreLog.h"
#include "RHI/Device.h"

#include <algorithm>
#include <bit>
#include <iterator>

namespace
{
PString GetShaderName(const PShader& Shader)
{
    const PShaderDesc& Desc = Shader.GetDesc();
    return PString::Format("{}.{}{}", PPath(Desc.VirtualPath).GetStem(), Desc.EntryPoint, Desc.GetDefineText());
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

PPipelineCache::PPipelineCache(PDevice& InDevice, const PShaderLibrary& InShaderLibrary)
    : Device(InDevice),
      ShaderLibrary(InShaderLibrary)
{
}

PPipelineCache::~PPipelineCache()
{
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

PPipelineHandle PPipelineCache::GetPipeline(const PGraphicsPipelineKey& Key)
{
    const PShader& VertexShader = ShaderLibrary.GetShader(Key.VertexShader);
    const PShader* PixelShader = Key.PixelShader.IsValid() ? &ShaderLibrary.GetShader(Key.PixelShader) : nullptr;
    if (!VertexShader.HasBytecode() || (PixelShader && !PixelShader->HasBytecode()))
    {
        return {};
    }

    PEntry& Entry = Entries.FindOrAdd(Key);
    const uint32 PixelVersion = PixelShader ? PixelShader->GetVersion() : 0;
    if (Entry.VertexVersion == VertexShader.GetVersion() && Entry.PixelVersion == PixelVersion)
    {
        return Entry.Pipeline;
    }

    PGraphicsPipelineDesc Desc;
    Desc.VertexShader = VertexShader.GetBytecode();
    Desc.PixelShader = PixelShader ? PixelShader->GetBytecode() : PShaderBytecode();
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
    const PString Name = GetName(Key);
    const PResult<PPipelineHandle> Pipeline = Device.CreateGraphicsPipeline(Desc, Name);

    Entry.VertexVersion = VertexShader.GetVersion();
    Entry.PixelVersion = PixelVersion;
    Entry.Error = Pipeline.IsOk() ? PString() : Pipeline.GetError();
    if (Pipeline.IsOk())
    {
        if (Entry.Pipeline.IsValid())
        {
            Device.DestroyGraphicsPipeline(Entry.Pipeline);
            PE_LOG(LogShader, Info, "Recreated pipeline '{}'", Name);
        }
        Entry.Pipeline = Pipeline.GetValue();
    }
    return Entry.Pipeline;
}

PComputePipelineHandle PPipelineCache::GetComputePipeline(const PComputePipelineKey& Key)
{
    const PShader& Shader = ShaderLibrary.GetShader(Key.ComputeShader);
    if (!Shader.HasBytecode())
    {
        return {};
    }

    PComputeEntry& Entry = ComputeEntries.FindOrAdd(Key);
    if (Entry.Version == Shader.GetVersion())
    {
        return Entry.Pipeline;
    }

    const PString Name = GetName(Key);
    const PResult<PComputePipelineHandle> Pipeline = Device.CreateComputePipeline({Shader.GetBytecode()}, Name);

    Entry.Version = Shader.GetVersion();
    Entry.Error = Pipeline.IsOk() ? PString() : Pipeline.GetError();
    if (Pipeline.IsOk())
    {
        if (Entry.Pipeline.IsValid())
        {
            Device.DestroyComputePipeline(Entry.Pipeline);
            PE_LOG(LogShader, Info, "Recreated pipeline '{}'", Name);
        }
        Entry.Pipeline = Pipeline.GetValue();
    }
    return Entry.Pipeline;
}

PPipelineHandle PPipelineCache::GetCurrentPipeline(const PGraphicsPipelineKey& Key)
{
    const PPipelineHandle Pipeline = GetPipeline(Key);
    const PEntry* Entry = Entries.Find(Key);
    return Entry && Entry->Error.IsEmpty() ? Pipeline : PPipelineHandle();
}

PComputePipelineHandle PPipelineCache::GetCurrentComputePipeline(const PComputePipelineKey& Key)
{
    const PComputePipelineHandle Pipeline = GetComputePipeline(Key);
    const PComputeEntry* Entry = ComputeEntries.Find(Key);
    return Entry && Entry->Error.IsEmpty() ? Pipeline : PComputePipelineHandle();
}

int32 PPipelineCache::GetPipelineCount() const
{
    return Entries.Num() + ComputeEntries.Num();
}

int32 PPipelineCache::GetErrorCount() const
{
    int32 Count = 0;
    for (const auto& [Key, Entry] : Entries)
    {
        Count += HasError(Key, Entry) ? 1 : 0;
    }
    for (const auto& [Key, Entry] : ComputeEntries)
    {
        Count += HasError(Key, Entry) ? 1 : 0;
    }
    return Count;
}

PArray<PPipelineError> PPipelineCache::GetErrors() const
{
    PArray<PPipelineError> Errors;
    for (const auto& [Key, Entry] : Entries)
    {
        if (HasError(Key, Entry))
        {
            Errors.Add({GetName(Key), Entry.Error});
        }
    }
    for (const auto& [Key, Entry] : ComputeEntries)
    {
        if (HasError(Key, Entry))
        {
            Errors.Add({GetName(Key), Entry.Error});
        }
    }
    return Errors;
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

bool PPipelineCache::HasError(const PGraphicsPipelineKey& Key, const PEntry& Entry) const
{
    return !Entry.Error.IsEmpty() && ShaderLibrary.GetShader(Key.VertexShader).IsUsed() &&
           (!Key.PixelShader.IsValid() || ShaderLibrary.GetShader(Key.PixelShader).IsUsed());
}

bool PPipelineCache::HasError(const PComputePipelineKey& Key, const PComputeEntry& Entry) const
{
    return !Entry.Error.IsEmpty() && ShaderLibrary.GetShader(Key.ComputeShader).IsUsed();
}
