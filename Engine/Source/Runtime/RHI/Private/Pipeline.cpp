#include "RHI/Pipeline.h"

#include "Core/Assert.h"
#include "Core/Misc/Hash.h"
#include "D3D12Common.h"

#include <utility>

PVertexLayout::PVertexLayout(std::initializer_list<PVertexElement> Items)
{
    PE_ASSERT(Items.size() <= MaxElements);
    for (const PVertexElement& Item : Items)
    {
        PE_ASSERT(!Item.Semantic.IsNone() && Item.Stream < MaxStreams);
        Elements[ElementCount++] = Item;
    }
}

uint64 PVertexLayout::GetHash() const
{
    uint64 Hash = static_cast<uint64>(ElementCount);
    for (int32 Index = 0; Index < ElementCount; ++Index)
    {
        const PVertexElement& Element = Elements[Index];
        Hash = PHash::Combine(Hash, Element.Semantic.GetHash());
        Hash = PHash::Combine(Hash, Element.SemanticIndex);
        Hash = PHash::Combine(Hash, static_cast<uint64>(Element.Format));
        Hash = PHash::Combine(Hash, Element.Stream);
        Hash = PHash::Combine(Hash, Element.Offset);
    }
    return Hash;
}

PGraphicsPipeline::PGraphicsPipeline(PComPtr<ID3D12PipelineState> InState, PStringView InName)
    : State(std::move(InState)),
      Name(InName)
{
}

const PString& PGraphicsPipeline::GetName() const
{
    return Name;
}

ID3D12PipelineState* PGraphicsPipeline::GetNative() const
{
    return State.Get();
}

PComputePipeline::PComputePipeline(PComPtr<ID3D12PipelineState> InState, PStringView InName)
    : State(std::move(InState)),
      Name(InName)
{
}

const PString& PComputePipeline::GetName() const
{
    return Name;
}

ID3D12PipelineState* PComputePipeline::GetNative() const
{
    return State.Get();
}
