#include "RHI/Pipeline.h"

#include "D3D12Common.h"

#include <utility>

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
