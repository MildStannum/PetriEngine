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
    return PString::Format("{}.{}", PPath(Desc.VirtualPath).GetStem(), Desc.EntryPoint);
}
}

uint64 PGraphicsPipelineKey::GetHash() const
{
    uint64 Hash = PHash::Combine(VertexShader.GetHash(), PixelShader.GetHash());
    Hash = PHash::Combine(Hash, static_cast<uint64>(ColorFormat));
    Hash = PHash::Combine(Hash, static_cast<uint64>(DepthFormat));
    Hash = PHash::Combine(Hash, static_cast<uint64>(CullMode));
    Hash = PHash::Combine(Hash, bDepthTest ? 1 : 0);
    Hash = PHash::Combine(Hash, bDepthWrite ? 1 : 0);
    return PHash::Combine(Hash, static_cast<uint64>(DepthCompare));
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
    Desc.ColorFormat = Key.ColorFormat;
    Desc.DepthFormat = Key.DepthFormat;
    Desc.CullMode = Key.CullMode;
    Desc.bDepthTest = Key.bDepthTest;
    Desc.bDepthWrite = Key.bDepthWrite;
    Desc.DepthCompare = Key.DepthCompare;
    const PString Name = GetName(Key);
    const PResult<PPipelineHandle> Pipeline = Device.CreateGraphicsPipeline(Desc, Name);

    Entry.VertexVersion = VertexShader.GetVersion();
    Entry.PixelVersion = PixelShader.GetVersion();
    Entry.Error = Pipeline.IsOk() ? PString() : Pipeline.GetError();
    UpdateErrors();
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

int32 PPipelineCache::GetPipelineCount() const
{
    return Entries.Num();
}

int32 PPipelineCache::GetErrorCount() const
{
    return Errors.Num();
}

const PArray<PPipelineError>& PPipelineCache::GetErrors() const
{
    return Errors;
}

PString PPipelineCache::GetName(const PGraphicsPipelineKey& Key) const
{
    return PString::Format(
        "{} + {}",
        GetShaderName(ShaderLibrary.GetShader(Key.VertexShader)),
        GetShaderName(ShaderLibrary.GetShader(Key.PixelShader)));
}

void PPipelineCache::UpdateErrors()
{
    Errors.Clear();
    for (const auto& [Key, Entry] : Entries)
    {
        if (!Entry.Error.IsEmpty())
        {
            Errors.Add({GetName(Key), Entry.Error});
        }
    }
}
