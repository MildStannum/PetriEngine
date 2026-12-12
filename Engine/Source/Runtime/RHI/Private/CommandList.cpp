#include "RHI/CommandList.h"

#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "D3D12Common.h"
#include "D3D12Convert.h"
#include "DescriptorHeap.h"
#include "RHI/Device.h"

PCommandList::PCommandList(PDevice& InDevice, PStringView Name) : Device(InDevice)
{
    PE_CHECK_HR(Device.GetNative()->CreateCommandList1(
        0, D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_FLAG_NONE, IID_PPV_ARGS(List.GetAddressOf())));
    List->SetName(PWideString(Name).CStr());
}

PCommandList::~PCommandList() = default;

void PCommandList::Transition(PTextureHandle Texture, PTextureState State)
{
    PTexture& Target = Device.GetTexture(Texture);
    if (Target.State == State)
    {
        return;
    }

    const PBarrierState Before = PD3D12Convert::ToBarrierState(Target.State);
    const PBarrierState After = PD3D12Convert::ToBarrierState(State);
    D3D12_TEXTURE_BARRIER Barrier = {};
    Barrier.SyncBefore = Before.Sync;
    Barrier.SyncAfter = After.Sync;
    Barrier.AccessBefore = Before.Access;
    Barrier.AccessAfter = After.Access;
    Barrier.LayoutBefore = Before.Layout;
    Barrier.LayoutAfter = After.Layout;
    Barrier.pResource = Target.GetNative();
    Barrier.Subresources.IndexOrFirstMipLevel = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

    D3D12_BARRIER_GROUP Group = {};
    Group.Type = D3D12_BARRIER_TYPE_TEXTURE;
    Group.NumBarriers = 1;
    Group.pTextureBarriers = &Barrier;
    List->Barrier(1, &Group);
    Target.State = State;
}

void PCommandList::ClearRenderTarget(PTextureHandle Texture, const PLinearColor& Color)
{
    const PTexture& Target = Device.GetTexture(Texture);
    PE_ASSERT(Target.State == PTextureState::RenderTarget);
    const float Values[] = {Color.R, Color.G, Color.B, Color.A};
    List->ClearRenderTargetView(Device.RenderTargetHeap->GetCpuHandle(Target.RenderTargetIndex), Values, 0, nullptr);
}

void PCommandList::ClearDepth(PTextureHandle Texture, float Depth)
{
    const PTexture& Target = Device.GetTexture(Texture);
    PE_ASSERT(Target.State == PTextureState::DepthWrite);
    List->ClearDepthStencilView(
        Device.DepthStencilHeap->GetCpuHandle(Target.DepthStencilIndex), D3D12_CLEAR_FLAG_DEPTH, Depth, 0, 0, nullptr);
}

void PCommandList::SetRenderTargets(PTextureHandle Color, PTextureHandle Depth)
{
    const PTexture& ColorTarget = Device.GetTexture(Color);
    PE_ASSERT(ColorTarget.State == PTextureState::RenderTarget);
    const D3D12_CPU_DESCRIPTOR_HANDLE ColorView = Device.RenderTargetHeap->GetCpuHandle(ColorTarget.RenderTargetIndex);

    if (Depth.IsValid())
    {
        const PTexture& DepthTarget = Device.GetTexture(Depth);
        PE_ASSERT(DepthTarget.State == PTextureState::DepthWrite);
        const D3D12_CPU_DESCRIPTOR_HANDLE DepthView = Device.DepthStencilHeap->GetCpuHandle(
            DepthTarget.DepthStencilIndex);
        List->OMSetRenderTargets(1, &ColorView, FALSE, &DepthView);
    }
    else
    {
        List->OMSetRenderTargets(1, &ColorView, FALSE, nullptr);
    }

    const PTextureDesc& Desc = ColorTarget.GetDesc();
    const D3D12_VIEWPORT Viewport = {
        0.0f, 0.0f, static_cast<float>(Desc.Width), static_cast<float>(Desc.Height), 0.0f, 1.0f};
    const D3D12_RECT Scissor = {0, 0, Desc.Width, Desc.Height};
    List->RSSetViewports(1, &Viewport);
    List->RSSetScissorRects(1, &Scissor);
}

ID3D12GraphicsCommandList7* PCommandList::GetNative() const
{
    return List.Get();
}

void PCommandList::Reset(ID3D12CommandAllocator* Allocator)
{
    PE_CHECK_HR(List->Reset(Allocator, nullptr));
}

void PCommandList::Close()
{
    PE_CHECK_HR(List->Close());
}
