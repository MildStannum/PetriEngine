#include "RHI/Pipeline.h"

#include "Core/Assert.h"
#include "Core/Misc/Hash.h"
#include "D3D12Common.h"

#include <utility>

PBlendDesc PBlendDesc::AlphaBlend()
{
    return {true, PBlendFactor::SourceAlpha, PBlendFactor::InverseSourceAlpha, PBlendFactor::Zero, PBlendFactor::One};
}

PBlendDesc PBlendDesc::Additive()
{
    return {true, PBlendFactor::One, PBlendFactor::One, PBlendFactor::Zero, PBlendFactor::One};
}

uint64 PBlendDesc::GetHash() const
{
    uint64 Hash = bEnabled ? 1 : 0;
    Hash = PHash::Combine(Hash, static_cast<uint64>(SourceColor));
    Hash = PHash::Combine(Hash, static_cast<uint64>(DestColor));
    Hash = PHash::Combine(Hash, static_cast<uint64>(SourceAlpha));
    return PHash::Combine(Hash, static_cast<uint64>(DestAlpha));
}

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

int32 PGraphicsPipelineDesc::GetColorCount() const
{
    int32 Count = 0;
    while (Count < MaxColorTargets && ColorFormats[Count] != PPixelFormat::Unknown)
    {
        ++Count;
    }
    return Count;
}

PGraphicsPipeline::PGraphicsPipeline(PComPtr<ID3D12PipelineState> InState, PStringView InName)
    : State(std::move(InState)),
      Name(InName)
{
}

PGraphicsPipeline::PGraphicsPipeline(PGraphicsPipeline&& Other) noexcept = default;

PGraphicsPipeline::~PGraphicsPipeline() = default;

PGraphicsPipeline& PGraphicsPipeline::operator=(PGraphicsPipeline&& Other) noexcept = default;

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

PComputePipeline::PComputePipeline(PComputePipeline&& Other) noexcept = default;

PComputePipeline::~PComputePipeline() = default;

PComputePipeline& PComputePipeline::operator=(PComputePipeline&& Other) noexcept = default;

const PString& PComputePipeline::GetName() const
{
    return Name;
}

ID3D12PipelineState* PComputePipeline::GetNative() const
{
    return State.Get();
}
