#include "RenderCore/RenderGraph.h"

#include "Core/Assert.h"
#include "RenderCore/RenderCoreLog.h"
#include "RenderCore/RenderGraphPool.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

#include <utility>

namespace
{
bool IsDepthFormat(PPixelFormat Format)
{
    return Format == PPixelFormat::D32Float;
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
        if (Read.Name == Name)
        {
            const PTextureHandle Texture = Graph.Textures[Read.TextureIndex].Handle;
            return Graph.Device.GetTexture(Texture).GetShaderResourceIndex();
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
            if (Access.Name == Name)
            {
                return Graph.Textures[Access.TextureIndex].Desc;
            }
        }
    }
    PE_ASSERT(false);
    static const PGraphTextureDesc Empty;
    return Empty;
}

PPixelFormat PRenderGraphContext::GetColorFormat() const
{
    return Graph.Textures[Pass.ColorIndex].Desc.Format;
}

PPixelFormat PRenderGraphContext::GetDepthFormat() const
{
    return Pass.DepthIndex != IndexNone ? Graph.Textures[Pass.DepthIndex].Desc.Format : PPixelFormat::Unknown;
}

PRenderGraphPass::PRenderGraphPass(PName InName) : Name(InName)
{
}

PRenderGraphPass& PRenderGraphPass::Read(PName TextureName)
{
    Reads.Add({TextureName});
    return *this;
}

PRenderGraphPass& PRenderGraphPass::Write(PName TextureName, PLoadAction Action)
{
    Writes.Add({TextureName, Action});
    return *this;
}

void PRenderGraphPass::Execute(PFunction<void(PRenderGraphContext&)> InFunction)
{
    Function = std::move(InFunction);
}

PRenderGraph::PRenderGraph(PRenderGraphPool& InPool) : Pool(InPool), Device(InPool.Device)
{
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
    PE_ASSERT(!bExecuted);
    return *Passes.Emplace(PUniquePtr<PRenderGraphPass>::Make(Name));
}

void PRenderGraph::Execute(PCommandList& CommandList)
{
    PE_ASSERT(!bExecuted);
    bExecuted = true;

    for (const PUniquePtr<PRenderGraphPass>& Pass : Passes)
    {
        PE_ASSERT(Pass->Function);
        Pass->bSkipped = !CheckTextures(*Pass);
        if (!Pass->bSkipped)
        {
            ResolveTextures(*Pass);
        }
    }

    FindUsedPasses();
    FindLifetimes();
    for (int32 Index = 0; Index < Passes.Num(); ++Index)
    {
        if (Passes[Index]->bUsed)
        {
            RunPass(Index, CommandList);
        }
    }
    UpdatePassInfos();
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

bool PRenderGraph::CheckTextures(const PRenderGraphPass& Pass)
{
    bool bValid = true;
    const auto Fail = [&](PName TextureName, const char* Reason)
    {
        bValid = false;
        if (Pool.MarkReported(Pass.Name, TextureName))
        {
            PE_LOG(LogRenderGraph, Error, "Skipped pass '{}': texture '{}' {}", Pass.Name, TextureName, Reason);
        }
    };

    for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
    {
        const int32* Index = TextureIndices.Find(Read.Name);
        if (!Index)
        {
            Fail(Read.Name, "does not exist");
        }
        else if (!Textures[*Index].bImported && !Textures[*Index].bWritten)
        {
            Fail(Read.Name, "has no content, because no earlier pass draws to it");
        }
    }
    for (const PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        if (!HasTexture(Write.Name))
        {
            Fail(Write.Name, "does not exist");
        }
    }
    return bValid;
}

void PRenderGraph::ResolveTextures(PRenderGraphPass& Pass)
{
    for (PRenderGraphPass::PAccess& Read : Pass.Reads)
    {
        Read.TextureIndex = *TextureIndices.Find(Read.Name);
    }

    for (PRenderGraphPass::PAccess& Write : Pass.Writes)
    {
        Write.TextureIndex = *TextureIndices.Find(Write.Name);
        for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
        {
            if (Read.TextureIndex == Write.TextureIndex)
            {
                PE_ASSERT(!Textures[Read.TextureIndex].bImported);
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

        int32& TargetIndex = IsDepthFormat(Texture.Desc.Format) ? Pass.DepthIndex : Pass.ColorIndex;
        PE_ASSERT(TargetIndex == IndexNone);
        TargetIndex = Write.TextureIndex;
    }

    PE_ASSERT(Pass.ColorIndex != IndexNone);
    if (Pass.DepthIndex != IndexNone)
    {
        PE_ASSERT(Textures[Pass.ColorIndex].Desc.Width == Textures[Pass.DepthIndex].Desc.Width);
        PE_ASSERT(Textures[Pass.ColorIndex].Desc.Height == Textures[Pass.DepthIndex].Desc.Height);
    }
}

void PRenderGraph::FindUsedPasses()
{
    // Whether a later pass needs the content of each texture.
    PArray<uint8> Needed;
    Needed.SetNum(Textures.Num());

    for (int32 Index = Passes.Num() - 1; Index >= 0; --Index)
    {
        PRenderGraphPass& Pass = *Passes[Index];
        if (Pass.bSkipped)
        {
            continue;
        }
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
            Needed[Read.TextureIndex] = 1;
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
            if (Texture.FirstPass == IndexNone)
            {
                Texture.FirstPass = Index;
            }
            Texture.LastPass = Index;
        };

        for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
        {
            AddUse(Read.TextureIndex, PTextureUsage::ShaderResource);
        }
        AddUse(Pass.ColorIndex, PTextureUsage::RenderTarget);
        if (Pass.DepthIndex != IndexNone)
        {
            AddUse(Pass.DepthIndex, PTextureUsage::DepthStencil);
        }
    }
}

void PRenderGraph::RunPass(int32 PassIndex, PCommandList& CommandList)
{
    const PRenderGraphPass& Pass = *Passes[PassIndex];

    // A texture is always drawn to before it is read, so only targets can be new.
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
        }
    }

    for (const PRenderGraphPass::PAccess& Read : Pass.Reads)
    {
        CommandList.Transition(Textures[Read.TextureIndex].Handle, PTextureState::ShaderResource);
    }
    const PTextureHandle Color = Textures[Pass.ColorIndex].Handle;
    CommandList.Transition(Color, PTextureState::RenderTarget);
    PTextureHandle Depth;
    if (Pass.DepthIndex != IndexNone)
    {
        Depth = Textures[Pass.DepthIndex].Handle;
        CommandList.Transition(Depth, PTextureState::DepthWrite);
    }
    CommandList.SetRenderTargets(Color, Depth);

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

    PRenderGraphContext Context(CommandList, *this, Pass);
    Pass.Function(Context);

    for (PGraphTexture& Texture : Textures)
    {
        if (Texture.LastPass == PassIndex)
        {
            Pool.ReleaseTexture(Texture.Handle);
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
        for (const PRenderGraphPass::PAccess& Read : Pass->Reads)
        {
            Info.Reads.Add(Read.Name);
        }
        for (const PRenderGraphPass::PAccess& Write : Pass->Writes)
        {
            Info.Writes.Add(Write.Name);
        }
        Info.bSkipped = Pass->bSkipped;
        Info.bCulled = !Pass->bSkipped && !Pass->bUsed;
    }
}
