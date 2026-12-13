#include "RenderCore/PipelineCache.h"

#include "Core/Containers/String.h"
#include "Core/Misc/Hash.h"
#include "Core/Misc/Path.h"
#include "RenderCore/RenderCoreLog.h"
#include "RHI/Device.h"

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
    Hash = PHash::Combine(Hash, static_cast<uint64>(ColorFormat));
    Hash = PHash::Combine(Hash, static_cast<uint64>(DepthFormat));
    Hash = PHash::Combine(Hash, static_cast<uint64>(CullMode));
    Hash = PHash::Combine(Hash, bDepthTest ? 1 : 0);
    Hash = PHash::Combine(Hash, bDepthWrite ? 1 : 0);
    Hash = PHash::Combine(Hash, static_cast<uint64>(DepthCompare));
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
    const PShader& PixelShader = ShaderLibrary.GetShader(Key.PixelShader);
    if (!VertexShader.HasBytecode() || !PixelShader.HasBytecode())
    {
        return {};
    }

    PEntry& Entry = Entries.FindOrAdd(Key);
    if (Entry.VertexVersion == VertexShader.GetVersion() && Entry.PixelVersion == PixelShader.GetVersion())
    {
        return Entry.Pipeline;
    }

    PGraphicsPipelineDesc Desc;
    Desc.VertexShader = VertexShader.GetBytecode();
    Desc.PixelShader = PixelShader.GetBytecode();
    Desc.VertexLayout = Key.VertexLayout;
    Desc.ColorFormat = Key.ColorFormat;
    Desc.DepthFormat = Key.DepthFormat;
    Desc.CullMode = Key.CullMode;
    Desc.bDepthTest = Key.bDepthTest;
    Desc.bDepthWrite = Key.bDepthWrite;
    Desc.DepthCompare = Key.DepthCompare;
    Desc.Blend = Key.Blend;
    const PString Name = GetName(Key);
    const PResult<PPipelineHandle> Pipeline = Device.CreateGraphicsPipeline(Desc, Name);

    Entry.VertexVersion = VertexShader.GetVersion();
    Entry.PixelVersion = PixelShader.GetVersion();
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
    return PString::Format(
        "{} + {}",
        GetShaderName(ShaderLibrary.GetShader(Key.VertexShader)),
        GetShaderName(ShaderLibrary.GetShader(Key.PixelShader)));
}

PString PPipelineCache::GetName(const PComputePipelineKey& Key) const
{
    return GetShaderName(ShaderLibrary.GetShader(Key.ComputeShader));
}

bool PPipelineCache::HasError(const PGraphicsPipelineKey& Key, const PEntry& Entry) const
{
    return !Entry.Error.IsEmpty() && ShaderLibrary.GetShader(Key.VertexShader).IsUsed() &&
           ShaderLibrary.GetShader(Key.PixelShader).IsUsed();
}

bool PPipelineCache::HasError(const PComputePipelineKey& Key, const PComputeEntry& Entry) const
{
    return !Entry.Error.IsEmpty() && ShaderLibrary.GetShader(Key.ComputeShader).IsUsed();
}
