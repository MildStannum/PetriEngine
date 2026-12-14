#include "RenderCore/RenderGraph.h"

#include "Core/Assert.h"
#include "Core/Misc/SimilarName.h"
#include "RenderCore/FrameConstants.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/RenderCoreLog.h"
#include "RenderCore/ViewConstants.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

#include <cstring>
#include <utility>

namespace
{
// Matches PDrawConstants in DebugView.hlsl.
struct PDebugViewConstants
{
    uint32 SourceIndex = 0;
    uint32 Channel = 0;
    float Min = 0.0f;
    float Max = 0.0f;
};

bool IsDepthFormat(PPixelFormat Format)
{
    return Format == PPixelFormat::D32Float;
}

bool HasOneChannel(PPixelFormat Format)
{
    return Format == PPixelFormat::R8Unorm || Format == PPixelFormat::R16Float || Format == PPixelFormat::R32Float ||
           Format == PPixelFormat::D32Float;
}

PString JoinNames(const PArray<PString>& Names)
{
    PString Text;
    for (const PString& Name : Names)
    {
        Text += Text.IsEmpty() ? "" : ", ";
        Text += Name;
    }
    return Text;
}
}

PRenderGraphContext::PRenderGraphContext(
    PCommandList& InCommandList, const PRenderGraph& InGraph, const PRenderGraphPass& InPass)
    : CommandList(InCommandList),
      Graph(InGraph),
      Pass(InPass)
{
}

PCommandList& PRenderGraphContext::GetCommandList() const
{
    return CommandList;
}

uint32 PRenderGraphContext::GetIndex(PName Name) const
{
    for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
    {
        if (Read.Name == Name && Read.TextureIndex != IndexNone)
        {
            const PTextureHandle Texture = Graph.Textures[Read.TextureIndex].Handle;
            return Graph.Device.GetTexture(Texture).GetShaderResourceIndex();
        }
    }
    for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        if (Write.Name == Name && Write.bInPlace)
        {
            const PTextureHandle Texture = Graph.Textures[Write.TextureIndex].Handle;
            return Graph.Device.GetTexture(Texture).GetUnorderedAccessIndex();
        }
    }
    PE_ASSERT(false);
    return PDevice::InvalidDescriptorIndex;
}

uint32 PRenderGraphContext::GetWriteIndex(PName Name, int32 Mip) const
{
    PE_ASSERT(Pass.Type == PRenderGraphPassType::Compute);
    for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        if (Write.Name == Name)
        {
            const PTextureHandle Texture = Graph.Textures[Write.TextureIndex].Handle;
            return Graph.Device.GetTexture(Texture).GetUnorderedAccessIndex(Mip);
        }
    }
    PE_ASSERT(false);
    return PDevice::InvalidDescriptorIndex;
}

const PGraphTextureDesc& PRenderGraphContext::GetDesc(PName Name) const
{
    for (const PArray<PRenderGraphPass::PAccess>* Accesses : {&Pass.Reads, &Pass.Writes})
    {
        for (const PRenderGraphPass::PAccess& Access : *Accesses)
        {
            if (Access.Name == Name && Access.TextureIndex != IndexNone)
            {
                return Graph.Textures[Access.TextureIndex].Desc;
            }
        }
    }
    PE_ASSERT(false);
    static const PGraphTextureDesc Empty;
    return Empty;
}

bool PRenderGraphContext::HasContent(PName Name) const
{
    for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
    {
        if (Read.Name == Name)
        {
            return Read.TextureIndex != IndexNone;
        }
    }
    PE_ASSERT(false);
    return false;
}

void PRenderGraphContext::SetViewConstants(const PViewConstants& Constants) const
{
    CommandList.SetViewConstants(UploadConstants(&Constants, sizeof(Constants)));
}

void PRenderGraphContext::SetFrameConstants(const PFrameConstants& Constants) const
{
    CommandList.SetFrameConstants(UploadConstants(&Constants, sizeof(Constants)));
}

uint64 PRenderGraphContext::UploadConstants(const void* Data, uint64 Size) const
{
    const PUploadAllocation Upload = Graph.Device.AllocateUpload(Size, PDevice::ConstantBufferAlignment);
    std::memcpy(Upload.Data, Data, Size);
    return Upload.GpuAddress;
}

void PRenderGraphContext::SetPassConstantData(const void* Data, uint64 Size) const
{
    CommandList.SetPassConstants(UploadConstants(Data, Size));
}

void PRenderGraphContext::SetTargetFormats(PGraphicsPipelineKey& Key) const
{
    for (int32 Index = 0; Index < PGraphicsPipelineDesc::MaxColorTargets; ++Index)
    {
        Key.ColorFormats[Index] = Index < Pass.ColorCount ? GetColorFormat(Index) : PPixelFormat::Unknown;
    }
    Key.DepthFormat = GetDepthFormat();
}

int32 PRenderGraphContext::GetColorCount() const
{
    return Pass.ColorCount;
}

PPixelFormat PRenderGraphContext::GetColorFormat(int32 Index) const
{
    PE_ASSERT(Index >= 0 && Index < Pass.ColorCount);
    return Graph.Textures[Pass.ColorIndices[Index]].Desc.Format;
}

PPixelFormat PRenderGraphContext::GetDepthFormat() const
{
    return Pass.DepthIndex != IndexNone ? Graph.Textures[Pass.DepthIndex].Desc.Format : PPixelFormat::Unknown;
}

PRenderGraphPass::PRenderGraphPass(
    PRenderGraph& InGraph, PName InName, PRenderGraphPassType InType, PShaderHandle InShader)
    : Graph(InGraph),
      Name(InName),
      Type(InType),
      Shader(InShader)
{
}

PRenderGraphPass& PRenderGraphPass::Read(PName TextureName)
{
    Reads.Add({TextureName});
    return *this;
}

PRenderGraphPass& PRenderGraphPass::ReadOptional(PName TextureName)
{
    PAccess& Access = Reads.Emplace();
    Access.Name = TextureName;
    Access.bOptional = true;
    return *this;
}

PRenderGraphPass& PRenderGraphPass::Write(PName TextureName, PLoadAction Action)
{
    Writes.Add({TextureName, Type == PRenderGraphPassType::Compute ? PLoadAction::Clear : Action});
    return *this;
}

PRenderGraphPass& PRenderGraphPass::ReadWrite(PName TextureName)
{
    PE_ASSERT(Type == PRenderGraphPassType::Compute);
    Writes.Add({TextureName, PLoadAction::Load, true});
    return *this;
}

PRenderGraphPass& PRenderGraphPass::AlwaysRun()
{
    bAlwaysRun = true;
    return *this;
}

PRenderGraphPass& PRenderGraphPass::SetBlend(const PBlendDesc& InBlend)
{
    PE_ASSERT(Type == PRenderGraphPassType::Fullscreen);
    Blend = InBlend;
    return *this;
}

void PRenderGraphPass::Execute(PFunction<void(PRenderGraphContext&)> InFunction)
{
    PE_ASSERT(InFunction && !Function);
    Function = std::move(InFunction);
    Graph.AddDebugViewPass(*this);
    Graph.RunPassExtensions(*this);
}

PRenderGraph::PRenderGraph(PRenderGraphPool& InPool, PRenderExtensions& InExtensions)
    : Pool(InPool),
      Device(InPool.Device),
      Extensions(InExtensions)
{
    DebugViewInfo.Result = Pool.DebugView.PassName.IsNone() ? PDebugViewResult::Off : PDebugViewResult::NoPass;
}

PRenderGraph::~PRenderGraph() = default;

void PRenderGraph::CreateTexture(PName Name, const PGraphTextureDesc& Desc)
{
    PE_ASSERT(Desc.Width > 0 && Desc.Height > 0);
    PE_ASSERT(Desc.Format != PPixelFormat::Unknown);

    PGraphTexture Texture;
    Texture.Name = Name;
    Texture.Desc = Desc;
    AddTexture(std::move(Texture));
}

void PRenderGraph::ImportTexture(PName Name, PTextureHandle Handle)
{
    const PTextureDesc& Desc = Device.GetTexture(Handle).GetDesc();
    PGraphTexture Texture;
    Texture.Name = Name;
    Texture.Desc = {Desc.Width, Desc.Height, Desc.Format, Desc.ClearColor, Desc.ClearDepth};
    Texture.Handle = Handle;
    Texture.Usage = Desc.Usage;
    Texture.bImported = true;
    AddTexture(std::move(Texture));
}

void PRenderGraph::KeepTexture(PName Name)
{
    PE_ASSERT(!bExecuted);
    if (!KeptNames.Contains(Name))
    {
        KeptNames.Add(Name);
    }
}

bool PRenderGraph::ImportPrevious(PName Name, PName NewName)
{
    for (const PRenderGraphPool::PKeptTexture& Kept : Pool.KeptTextures)
    {
        if (Kept.Name == Name)
        {
            const bool bAdded = !HasTexture(NewName);
            ImportTexture(NewName, Kept.Texture);
            if (bAdded)
            {
                Textures.Last().bReadOnly = true;
            }
            return bAdded;
        }
    }
    return false;
}

bool PRenderGraph::HasTexture(PName Name) const
{
    return TextureIndices.Contains(Name);
}

const PGraphTextureDesc& PRenderGraph::GetTextureDesc(PName Name) const
{
    PE_ASSERT(HasTexture(Name));
    return Textures[*TextureIndices.Find(Name)].Desc;
}

PRenderGraphPass& PRenderGraph::AddRasterPass(PName Name)
{
    return AddPass(Name, PRenderGraphPassType::Raster);
}

PRenderGraphPass& PRenderGraph::AddFullscreenPass(PName Name, PShaderHandle PixelShader)
{
    return AddPass(Name, PRenderGraphPassType::Fullscreen, PixelShader);
}

PRenderGraphPass& PRenderGraph::AddComputePass(PName Name, PShaderHandle ComputeShader)
{
    return AddPass(Name, PRenderGraphPassType::Compute, ComputeShader);
}

void PRenderGraph::SetFrameConstants(uint64 GpuAddress)
{
    FrameConstantsAddress = GpuAddress;
}

void PRenderGraph::SetViewConstants(uint64 GpuAddress)
{
    ViewConstantsAddress = GpuAddress;
}

void PRenderGraph::RunHook(PName Hook)
{
    PE_ASSERT(!bExecuted);
    PE_ASSERT(!ActiveHooks.Contains(Hook));
    Hooks.Add(Hook);
    ActiveHooks.Add(Hook);
    for (const PRenderExtensions::PExtension& Extension : Extensions.Hooks)
    {
        if (Extension.Name == Hook)
        {
            RunExtension(Extension, "hook");
        }
    }
    ActiveHooks.Pop();
}

void PRenderGraph::Execute(PCommandList& CommandList)
{
    PE_ASSERT(!bExecuted);
    bExecuted = true;
    Pool.UpdateGpuTimes();

    for (const PUniquePtr<PRenderGraphPass>& Pass : Passes)
    {
        PE_ASSERT(Pass->Function);
        if (Pass->bReplaced)
        {
            continue;
        }
        if (Pass.Get() == DebugViewPass)
        {
            // Otherwise the name would mean the texture before the source.
            if (DebugViewSource->bDisabled || DebugViewSource->bSkipped)
            {
                Pass->bSkipped = true;
                continue;
            }
        }
        else if (!Pool.IsPassEnabled(Pass->Name))
        {
            Pass->bDisabled = true;
            continue;
        }
        Pass->bSkipped = !CheckTextures(*Pass) || !FindPipeline(*Pass);
        if (!Pass->bSkipped)
        {
            ResolveTextures(*Pass);
        }
    }

    FindKeptTextures();
    FindUsedPasses();
    FindLifetimes();
    for (int32 Index = 0; Index < Passes.Num(); ++Index)
    {
        if (Passes[Index]->bUsed)
        {
            // Again for each pass, because a pass can bind its own.
            if (FrameConstantsAddress != 0)
            {
                CommandList.SetFrameConstants(FrameConstantsAddress);
            }
            if (ViewConstantsAddress != 0)
            {
                CommandList.SetViewConstants(ViewConstantsAddress);
            }
            RunPass(Index, CommandList);
        }
    }
    UpdateKeptTextures(CommandList);
    UpdatePassInfos();
    ReportUnusedExtensions();
}

void PRenderGraph::AddTexture(PGraphTexture&& Texture)
{
    PE_ASSERT(!bExecuted);
    PE_ASSERT(!Texture.Name.IsNone());

    const PName Name = Texture.Name;
    if (HasTexture(Name))
    {
        if (Pool.MarkReported(PName(), Name))
        {
            PE_LOG(LogRenderGraph, Error, "Texture '{}' already exists. The second one is ignored", Name);
        }
        return;
    }
    TextureIndices.Add(Name, Textures.Add(std::move(Texture)));
}

PRenderGraphPass& PRenderGraph::AddPass(PName Name, PRenderGraphPassType Type, PShaderHandle Shader)
{
    PE_ASSERT(!bExecuted);
    PE_ASSERT(!Name.IsNone());

    PUniquePtr<PRenderGraphPass> Pass = PUniquePtr<PRenderGraphPass>::Make(*this, Name, Type, Shader);
    Pass->OriginType = OriginType;
    Pass->OriginName = OriginName;
    Pass->bExtendable = !ActivePasses.Contains(Name);
    if (Pass->bExtendable)
    {
        for (const PRenderExtensions::PExtension& Replacement : Extensions.Replacements)
        {
            Pass->bReplaced |= Replacement.Name == Name;
        }
    }

    // A pass may have the name of the one it replaces.
    for (const PUniquePtr<PRenderGraphPass>& Other : Passes)
    {
        if (Other->Name == Name && Other->bReplaced == Pass->bReplaced && Pool.MarkReported(Name, PName()))
        {
            PE_LOG(LogRenderGraph, Warning, "More than one pass has the name '{}'", Name);
        }
    }
    return *Passes.Emplace(std::move(Pass));
}

void PRenderGraph::AddDebugViewPass(const PRenderGraphPass& Pass)
{
    const PDebugViewDesc& View = Pool.DebugView;
    if (View.PassName.IsNone() || Pass.Name != View.PassName || DebugViewPass)
    {
        return;
    }
    if (Pass.bReplaced)
    {
        // Stays if no pass with the name runs instead.
        DebugViewInfo.Result = PDebugViewResult::NotRun;
        return;
    }

    bool bWrites = false;
    for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        bWrites |= Write.Name == View.TextureName;
    }
    if (!bWrites)
    {
        DebugViewInfo.Result = PDebugViewResult::NoTexture;
        return;
    }
    if (!HasTexture(View.TextureName))
    {
        // The pass will be skipped.
        DebugViewInfo.Result = PDebugViewResult::NotRun;
        return;
    }
    const PGraphTexture& Viewed = Textures[*TextureIndices.Find(View.TextureName)];
    if (Viewed.bImported || Viewed.Desc.Format == PPixelFormat::R32Uint)
    {
        DebugViewInfo.Result = PDebugViewResult::Imported;
        return;
    }

    const PGraphTextureDesc Desc = GetTextureDesc(View.TextureName);
    DebugViewInfo = {PDebugViewResult::Captured, Desc.Width, Desc.Height, Desc.Format};
    ImportTexture(PRenderGraphPool::DebugViewName, Pool.PrepareDebugViewTexture(Desc.Width, Desc.Height));

    DebugViewSource = &Pass;
    DebugViewPass = &AddFullscreenPass(PRenderGraphPool::DebugViewName, Pool.DebugViewShader);
    DebugViewPass->bExtendable = false;
    DebugViewPass->bReplaced = false;
    DebugViewPass->Read(View.TextureName)
        .Write(PRenderGraphPool::DebugViewName)
        .Execute(
            [View, Format = Desc.Format](PRenderGraphContext& Context)
            {
                PDebugViewConstants Constants;
                Constants.SourceIndex = Context.GetIndex(View.TextureName);

                // Gray instead of red.
                const bool bGray = View.Channel == PDebugViewChannel::Rgb && HasOneChannel(Format);
                Constants.Channel = static_cast<uint32>(bGray ? PDebugViewChannel::R : View.Channel);
                Constants.Min = View.Min;
                Constants.Max = View.Max;
                Context.GetCommandList().SetDrawConstants(Constants);
            });
}

void PRenderGraph::RunPassExtensions(const PRenderGraphPass& Pass)
{
    if (!Pass.bExtendable)
    {
        return;
    }

    ActivePasses.Add(Pass.Name);
    if (Pass.bReplaced)
    {
        for (const PRenderExtensions::PExtension& Replacement : Extensions.Replacements)
        {
            if (Replacement.Name == Pass.Name)
            {
                RunExtension(Replacement, "replaces");
            }
        }
    }
    for (const PRenderExtensions::PExtension& Extension : Extensions.PassesAfter)
    {
        if (Extension.Name == Pass.Name)
        {
            RunExtension(Extension, "after");
        }
    }
    ActivePasses.Pop();
}

void PRenderGraph::RunExtension(const PRenderExtensions::PExtension& Extension, const char* InOriginType)
{
    const char* const OuterType = std::exchange(OriginType, InOriginType);
    const PName OuterName = std::exchange(OriginName, Extension.Name);
    ++Extensions.RunningCount;
    Extension.Function(*this);
    --Extensions.RunningCount;
    OriginType = OuterType;
    OriginName = OuterName;
}

bool PRenderGraph::CheckTextures(const PRenderGraphPass& Pass)
{
    if (Pass.Writes.IsEmpty() && !(Pass.bAlwaysRun && Pass.Type == PRenderGraphPassType::Compute))
    {
        if (Pool.MarkReported(Pass.Name, PName()))
        {
            PE_LOG(LogRenderGraph, Error, "Skipped pass '{}': it writes to no texture", Pass.Name);
        }
        return false;
    }

    bool bValid = true;
    const auto Fail = [&](PName TextureName, PStringView Reason)
    {
        bValid = false;
        if (Pool.MarkReported(Pass.Name, TextureName))
        {
            PE_LOG(LogRenderGraph, Error, "Skipped pass '{}': texture '{}' {}", Pass.Name, TextureName, Reason);
        }
    };

    const auto Check = [&](PName TextureName, bool bNeedsContent, bool bWrites, PTextureUsage Usage)
    {
        const int32* Index = TextureIndices.Find(TextureName);
        if (!Index)
        {
            PArray<PString> Names;
            for (const PGraphTexture& Texture : Textures)
            {
                Names.Add(Texture.Name.ToString());
            }
            Fail(TextureName, "does not exist" + PSimilarName::GetHint(TextureName.ToString(), Names));
            return;
        }

        const PGraphTexture& Texture = Textures[*Index];
        if (bNeedsContent && !Texture.bImported && !Texture.bWritten)
        {
            Fail(TextureName, "has no content, because no earlier pass writes to it");
        }
        if (Texture.bReadOnly && bWrites)
        {
            Fail(TextureName, "comes from the last frame, so passes can only read it");
        }
        if (Texture.bImported && !PEnumFlags::HasAll(Texture.Usage, Usage))
        {
            Fail(
                TextureName,
                Usage == PTextureUsage::ShaderResource
                    ? "was imported without the usage to read it"
                    : "was imported without the usage to write to it in a compute pass");
        }
    };

    for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
    {
        if (!Read.bOptional || HasTexture(Read.Name))
        {
            Check(Read.Name, !Read.bOptional, false, PTextureUsage::ShaderResource);
        }
    }
    const bool bCompute = Pass.Type == PRenderGraphPassType::Compute;
    const PRenderGraphPass::PAccess* FirstTarget = nullptr;
    int32 ColorCount = 0;
    for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        Check(Write.Name, Write.bInPlace, true, bCompute ? PTextureUsage::UnorderedAccess : PTextureUsage::None);
        if (!HasTexture(Write.Name))
        {
            continue;
        }

        const PGraphTexture& Texture = Textures[*TextureIndices.Find(Write.Name)];
        if (bCompute && !Device.SupportsUnorderedAccess(Texture.Desc.Format, Write.bInPlace))
        {
            Fail(
                Write.Name,
                PString::Format(
                    "has the format {}, which compute passes cannot {} on this GPU",
                    PPixelFormatInfo::Get(Texture.Desc.Format).Name,
                    Write.bInPlace ? "read and write" : "write to"));
        }
        if (!bCompute)
        {
            FirstTarget = FirstTarget ? FirstTarget : &Write;
            const PGraphTextureDesc& FirstDesc = GetTextureDesc(FirstTarget->Name);
            if (Texture.Desc.Width != FirstDesc.Width || Texture.Desc.Height != FirstDesc.Height)
            {
                Fail(
                    Write.Name,
                    PString::Format(
                        "is {}x{}, but the target '{}' of the pass is {}x{}",
                        Texture.Desc.Width,
                        Texture.Desc.Height,
                        FirstTarget->Name,
                        FirstDesc.Width,
                        FirstDesc.Height));
            }
            ColorCount += IsDepthFormat(Texture.Desc.Format) ? 0 : 1;
            if (ColorCount > PGraphicsPipelineDesc::MaxColorTargets)
            {
                Fail(
                    Write.Name,
                    PString::Format("is past the limit of {} color targets", PGraphicsPipelineDesc::MaxColorTargets));
            }
        }
        if (Pass.Type == PRenderGraphPassType::Fullscreen && IsDepthFormat(Texture.Desc.Format))
        {
            Fail(Write.Name, "has a depth format, which fullscreen passes cannot write to");
        }
        for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
        {
            if (Texture.bImported && Read.Name == Write.Name)
            {
                Fail(Write.Name, "was imported, so one pass cannot read and write it");
            }
        }
    }
    return bValid;
}

bool PRenderGraph::FindPipeline(PRenderGraphPass& Pass)
{
    if (Pass.Type == PRenderGraphPassType::Fullscreen)
    {
        PGraphicsPipelineKey Key;
        Key.VertexShader = Pool.FullscreenVertexShader;
        Key.PixelShader = Pass.Shader;
        for (int32 Index = 0; Index < Pass.Writes.Num(); ++Index)
        {
            Key.ColorFormats[Index] = GetTextureDesc(Pass.Writes[Index].Name).Format;
        }
        Key.CullMode = PCullMode::None;
        Key.Blend = Pass.Blend;
        Pass.GraphicsPipeline = Pool.PipelineCache.GetCurrentPipeline(Key);
        return Pass.GraphicsPipeline.IsValid();
    }
    if (Pass.Type == PRenderGraphPassType::Compute)
    {
        Pass.ComputePipeline = Pool.PipelineCache.GetCurrentComputePipeline({Pass.Shader});
        return Pass.ComputePipeline.IsValid();
    }
    return true;
}

void PRenderGraph::ResolveTextures(PRenderGraphPass& Pass)
{
    for (PRenderGraphPass::PAccess& Read : Pass.Reads)
    {
        const int32* Index = TextureIndices.Find(Read.Name);
        if (Index && (Textures[*Index].bImported || Textures[*Index].bWritten))
        {
            Read.TextureIndex = *Index;
        }
        PE_ASSERT(Read.bOptional || Read.TextureIndex != IndexNone);
    }

    for (PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        Write.TextureIndex = *TextureIndices.Find(Write.Name);
        for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
        {
            if (Read.TextureIndex == Write.TextureIndex)
            {
                PE_ASSERT(!Write.bInPlace);
                PGraphTexture Next;
                Next.Name = Write.Name;
                Next.Desc = Textures[Read.TextureIndex].Desc;
                Write.TextureIndex = Textures.Add(std::move(Next));
                TextureIndices.Add(Write.Name, Write.TextureIndex);
                break;
            }
        }

        PGraphTexture& Texture = Textures[Write.TextureIndex];
        if (!Texture.bImported && !Texture.bWritten)
        {
            Write.Action = PLoadAction::Clear;
        }
        Texture.bWritten = true;

        for (const PRenderGraphPass::PAccess& Other : Pass.Writes)
        {
            PE_ASSERT(&Other == &Write || Other.Name != Write.Name);
        }
        if (Pass.Type == PRenderGraphPassType::Compute)
        {
            continue;
        }

        if (IsDepthFormat(Texture.Desc.Format))
        {
            PE_ASSERT(Pass.DepthIndex == IndexNone);
            Pass.DepthIndex = Write.TextureIndex;
        }
        else
        {
            Pass.ColorIndices[Pass.ColorCount++] = Write.TextureIndex;
        }
    }
}

void PRenderGraph::FindKeptTextures()
{
    for (const PName Name : KeptNames)
    {
        const int32* Index = TextureIndices.Find(Name);
        if (Index && !Textures[*Index].bImported)
        {
            Textures[*Index].bKept = Textures[*Index].bWritten;
        }
        else if (Pool.MarkReported(PName(), Name))
        {
            PE_LOG(
                LogRenderGraph,
                Error,
                "Cannot keep texture '{}': it {}",
                Name,
                Index ? "was imported" : "does not exist");
        }
    }
}

void PRenderGraph::FindUsedPasses()
{
    // Whether a later pass or the next frame needs the content of each texture.
    PArray<uint8> Needed;
    Needed.SetNum(Textures.Num());
    for (int32 Index = 0; Index < Textures.Num(); ++Index)
    {
        Needed[Index] = Textures[Index].bKept ? 1 : 0;
    }

    for (int32 Index = Passes.Num() - 1; Index >= 0; --Index)
    {
        PRenderGraphPass& Pass = *Passes[Index];
        if (Pass.bSkipped || Pass.bReplaced || Pass.bDisabled)
        {
            continue;
        }
        Pass.bUsed = Pass.bAlwaysRun;
        for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
        {
            Pass.bUsed |= Textures[Write.TextureIndex].bImported || Needed[Write.TextureIndex] != 0;
        }
        if (!Pass.bUsed)
        {
            continue;
        }
        for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
        {
            Needed[Write.TextureIndex] = Write.Action == PLoadAction::Load ? 1 : 0;
        }
        for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
        {
            if (Read.TextureIndex != IndexNone)
            {
                Needed[Read.TextureIndex] = 1;
            }
        }
    }
}

void PRenderGraph::FindLifetimes()
{
    for (int32 Index = 0; Index < Passes.Num(); ++Index)
    {
        const PRenderGraphPass& Pass = *Passes[Index];
        if (!Pass.bUsed)
        {
            continue;
        }

        const auto AddUse = [&](int32 TextureIndex, PTextureUsage Usage)
        {
            PGraphTexture& Texture = Textures[TextureIndex];
            if (Texture.bImported)
            {
                PE_ASSERT(PEnumFlags::HasAll(Texture.Usage, Usage));
                return;
            }
            Texture.Usage = Texture.Usage | Usage;
            if (Texture.bKept)
            {
                Texture.Usage = Texture.Usage | PTextureUsage::ShaderResource;
            }
            if (Texture.FirstPass == IndexNone)
            {
                Texture.FirstPass = Index;
            }
            Texture.LastPass = Index;
        };

        for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
        {
            if (Read.TextureIndex != IndexNone)
            {
                AddUse(Read.TextureIndex, PTextureUsage::ShaderResource);
            }
        }
        if (Pass.Type == PRenderGraphPassType::Compute)
        {
            for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
            {
                AddUse(Write.TextureIndex, PTextureUsage::UnorderedAccess);
            }
            continue;
        }
        for (int32 ColorIndex = 0; ColorIndex < Pass.ColorCount; ++ColorIndex)
        {
            AddUse(Pass.ColorIndices[ColorIndex], PTextureUsage::RenderTarget);
        }
        if (Pass.DepthIndex != IndexNone)
        {
            AddUse(Pass.DepthIndex, PTextureUsage::DepthStencil);
        }
    }
}

void PRenderGraph::BindTargets(const PRenderGraphPass& Pass, PCommandList& CommandList)
{
    PTextureHandle Colors[PGraphicsPipelineDesc::MaxColorTargets];
    for (int32 Index = 0; Index < Pass.ColorCount; ++Index)
    {
        Colors[Index] = Textures[Pass.ColorIndices[Index]].Handle;
        CommandList.Transition(Colors[Index], PTextureState::RenderTarget);
    }
    PTextureHandle Depth;
    if (Pass.DepthIndex != IndexNone)
    {
        Depth = Textures[Pass.DepthIndex].Handle;
        CommandList.Transition(Depth, PTextureState::DepthWrite);
    }
    CommandList.SetRenderTargets(Colors, Pass.ColorCount, Depth);

    for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        const PGraphTexture& Texture = Textures[Write.TextureIndex];
        if (Write.Action != PLoadAction::Clear)
        {
            continue;
        }
        if (Write.TextureIndex == Pass.DepthIndex)
        {
            CommandList.ClearDepth(Texture.Handle, Texture.Desc.ClearDepth);
        }
        else
        {
            CommandList.ClearRenderTarget(Texture.Handle, Texture.Desc.ClearColor);
        }
    }
}

void PRenderGraph::RunPass(int32 PassIndex, PCommandList& CommandList)
{
    const PRenderGraphPass& Pass = *Passes[PassIndex];
    CommandList.BeginMarker(Pass.Name.ToString());
    const int32 BeginIndex = CommandList.WriteTimestamp();

    // A texture is always written before it is read, so only writes can need a new one.
    for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        PGraphTexture& Texture = Textures[Write.TextureIndex];
        if (Texture.FirstPass == PassIndex)
        {
            PTextureDesc Desc;
            Desc.Width = Texture.Desc.Width;
            Desc.Height = Texture.Desc.Height;
            Desc.Format = Texture.Desc.Format;
            Desc.Usage = Texture.Usage;
            Desc.ClearColor = Texture.Desc.ClearColor;
            Desc.ClearDepth = Texture.Desc.ClearDepth;
            Texture.Handle = Pool.AcquireTexture(Desc, Texture.Name);
            CommandList.ActivateTexture(Texture.Handle);
        }
    }

    for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
    {
        if (Read.TextureIndex != IndexNone)
        {
            CommandList.Transition(Textures[Read.TextureIndex].Handle, PTextureState::ShaderResource);
        }
    }
    if (Pass.Type == PRenderGraphPassType::Compute)
    {
        for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
        {
            const PTextureHandle Texture = Textures[Write.TextureIndex].Handle;
            if (Device.GetTexture(Texture).GetState() == PTextureState::UnorderedAccess)
            {
                CommandList.UnorderedAccessBarrier(Texture);
            }
            else
            {
                CommandList.Transition(Texture, PTextureState::UnorderedAccess);
            }
        }
        CommandList.SetComputePipeline(Pass.ComputePipeline);
    }
    else
    {
        BindTargets(Pass, CommandList);
        if (Pass.Type == PRenderGraphPassType::Fullscreen)
        {
            CommandList.SetPipeline(Pass.GraphicsPipeline);
        }
    }

    PRenderGraphContext Context(CommandList, *this, Pass);
    Pass.Function(Context);
    if (Pass.Type == PRenderGraphPassType::Fullscreen)
    {
        CommandList.Draw(3);
    }

    for (const PGraphTexture& Texture : Textures)
    {
        if (Texture.LastPass == PassIndex && !Texture.bKept)
        {
            CommandList.DeactivateTexture(Texture.Handle);
            Pool.ReleaseTexture(Texture.Handle);
        }
    }

    const int32 EndIndex = CommandList.WriteTimestamp();
    CommandList.EndMarker();
    Pool.AddTimestamps(Pass.Name, BeginIndex, EndIndex);
}

void PRenderGraph::UpdateKeptTextures(PCommandList& CommandList)
{
    for (const PRenderGraphPool::PKeptTexture& Kept : Pool.KeptTextures)
    {
        CommandList.DeactivateTexture(Kept.Texture);
        Pool.ReleaseTexture(Kept.Texture);
    }
    Pool.KeptTextures.Clear();
    for (const PGraphTexture& Texture : Textures)
    {
        if (Texture.bKept)
        {
            Pool.KeptTextures.Add({Texture.Name, Texture.Handle});
        }
    }
}

void PRenderGraph::UpdatePassInfos()
{
    Pool.Passes.Clear();
    for (const PUniquePtr<PRenderGraphPass>& Pass : Passes)
    {
        PRenderGraphPassInfo& Info = Pool.Passes.Emplace();
        Info.Name = Pass->Name;
        Info.Type = Pass->Type;
        for (const PRenderGraphPass::PAccess& Read : Pass->Reads)
        {
            Info.Reads.Add(Read.Name);
        }
        for (const PRenderGraphPass::PAccess& Write : Pass->Writes)
        {
            if (Write.bInPlace)
            {
                Info.Reads.Add(Write.Name);
            }
            Info.Writes.Add(Write.Name);
        }
        Info.bSkipped = Pass->bSkipped;
        Info.bReplaced = Pass->bReplaced;
        Info.bDisabled = Pass->bDisabled;
        Info.bCulled = !Pass->bSkipped && !Pass->bReplaced && !Pass->bDisabled && !Pass->bUsed;
        if (Pass->bUsed)
        {
            Info.GpuMilliseconds = Pool.GetGpuMilliseconds(Pass->Name);
        }
        if (Pass.Get() == DebugViewPass)
        {
            Info.Origin = "debug view";
        }
        else if (!Pass->OriginName.IsNone())
        {
            Info.Origin = PString::Format("{} {}", Pass->OriginType, Pass->OriginName);
        }
    }

    if (DebugViewPass && !DebugViewPass->bUsed)
    {
        DebugViewInfo.Result = PDebugViewResult::NotRun;
    }
    Pool.DebugViewInfo = DebugViewInfo;
}

void PRenderGraph::ReportUnusedExtensions()
{
    for (PRenderExtensions::PExtension& Extension : Extensions.Hooks)
    {
        if (Extension.bReported || Hooks.Contains(Extension.Name))
        {
            continue;
        }
        Extension.bReported = true;
        PArray<PString> Names;
        for (const PName Hook : Hooks)
        {
            Names.Add(Hook.ToString());
        }
        PE_LOG(
            LogRenderGraph,
            Warning,
            "There is no hook '{}' (the hooks are {}){}",
            Extension.Name,
            JoinNames(Names),
            PSimilarName::GetHint(Extension.Name.ToString(), Names));
    }

    const auto CheckPasses = [&](PArray<PRenderExtensions::PExtension>& PassExtensions, const char* FunctionName)
    {
        for (PRenderExtensions::PExtension& Extension : PassExtensions)
        {
            if (Extension.bReported)
            {
                continue;
            }
            bool bFound = false;
            for (const PUniquePtr<PRenderGraphPass>& Pass : Passes)
            {
                bFound |= Pass->Name == Extension.Name;
            }
            if (bFound)
            {
                continue;
            }
            Extension.bReported = true;
            PArray<PString> Names;
            for (const PUniquePtr<PRenderGraphPass>& Pass : Passes)
            {
                Names.Add(Pass->Name.ToString());
            }
            PE_LOG(
                LogRenderGraph,
                Warning,
                "{}: there is no pass '{}' (the passes are {}){}",
                FunctionName,
                Extension.Name,
                JoinNames(Names),
                PSimilarName::GetHint(Extension.Name.ToString(), Names));
        }
    };
    CheckPasses(Extensions.PassesAfter, "AddPassAfter");
    CheckPasses(Extensions.Replacements, "ReplacePass");
}
