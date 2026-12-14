#include "RHI/CommandList.h"

#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "D3D12Common.h"
#include "D3D12Convert.h"
#include "DescriptorHeap.h"
#include "RootSignature.h"

#include <cstring>

namespace
{
constexpr PBarrierState BufferCopyState = {D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_DEST};
constexpr PBarrierState BufferReadState = {
    D3D12_BARRIER_SYNC_ALL,
    D3D12_BARRIER_ACCESS_VERTEX_BUFFER | D3D12_BARRIER_ACCESS_INDEX_BUFFER | D3D12_BARRIER_ACCESS_CONSTANT_BUFFER |
        D3D12_BARRIER_ACCESS_SHADER_RESOURCE};

constexpr PBarrierState BufferShaderWriteState = {
    D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS};

// Whatever else uses the buffer.
constexpr PBarrierState BufferAnyState = {D3D12_BARRIER_SYNC_ALL, D3D12_BARRIER_ACCESS_COMMON};
constexpr PBarrierState BufferCopySourceState = {D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_SOURCE};

void TransitionTexture(
    ID3D12GraphicsCommandList7* List, ID3D12Resource* Texture, const PBarrierState& Before, const PBarrierState& After)
{
    D3D12_TEXTURE_BARRIER Barrier = {};
    Barrier.SyncBefore = Before.Sync;
    Barrier.SyncAfter = After.Sync;
    Barrier.AccessBefore = Before.Access;
    Barrier.AccessAfter = After.Access;
    Barrier.LayoutBefore = Before.Layout;
    Barrier.LayoutAfter = After.Layout;
    Barrier.pResource = Texture;
    Barrier.Subresources.IndexOrFirstMipLevel = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

    D3D12_BARRIER_GROUP Group = {};
    Group.Type = D3D12_BARRIER_TYPE_TEXTURE;
    Group.NumBarriers = 1;
    Group.pTextureBarriers = &Barrier;
    List->Barrier(1, &Group);
}

// Buffers have no layout, so that part of the states is ignored.
void TransitionBuffer(
    ID3D12GraphicsCommandList7* List, ID3D12Resource* Buffer, const PBarrierState& Before, const PBarrierState& After)
{
    D3D12_BUFFER_BARRIER Barrier = {};
    Barrier.SyncBefore = Before.Sync;
    Barrier.SyncAfter = After.Sync;
    Barrier.AccessBefore = Before.Access;
    Barrier.AccessAfter = After.Access;
    Barrier.pResource = Buffer;
    Barrier.Size = UINT64_MAX;

    D3D12_BARRIER_GROUP Group = {};
    Group.Type = D3D12_BARRIER_TYPE_BUFFER;
    Group.NumBarriers = 1;
    Group.pBufferBarriers = &Barrier;
    List->Barrier(1, &Group);
}
}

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

    PE_ASSERT(Target.State != PTextureState::Inactive && State != PTextureState::Inactive);
    PE_ASSERT(
        State != PTextureState::UnorderedAccess ||
        PEnumFlags::HasAny(Target.Desc.Usage, PTextureUsage::UnorderedAccess));
    TransitionTexture(
        List.Get(),
        Target.GetNative(),
        PD3D12Convert::ToBarrierState(Target.State),
        PD3D12Convert::ToBarrierState(State));
    Target.State = State;
}

void PCommandList::ActivateTexture(PTextureHandle Texture)
{
    PTexture& Target = Device.GetTexture(Texture);
    PE_ASSERT(Target.State == PTextureState::Inactive);
    PTextureState State = PTextureState::UnorderedAccess;
    if (PEnumFlags::HasAny(Target.Desc.Usage, PTextureUsage::RenderTarget))
    {
        State = PTextureState::RenderTarget;
    }
    else if (PEnumFlags::HasAny(Target.Desc.Usage, PTextureUsage::DepthStencil))
    {
        State = PTextureState::DepthWrite;
    }
    PE_ASSERT(
        State != PTextureState::UnorderedAccess ||
        PEnumFlags::HasAny(Target.Desc.Usage, PTextureUsage::UnorderedAccess));

    // Without this, RenderDoc replays did not keep the order with the texture that used the memory before.
    D3D12_GLOBAL_BARRIER Barrier = {};
    Barrier.SyncBefore = D3D12_BARRIER_SYNC_ALL;
    Barrier.SyncAfter = D3D12_BARRIER_SYNC_ALL;
    Barrier.AccessBefore = D3D12_BARRIER_ACCESS_COMMON;
    Barrier.AccessAfter = D3D12_BARRIER_ACCESS_COMMON;
    D3D12_BARRIER_GROUP Group = {};
    Group.Type = D3D12_BARRIER_TYPE_GLOBAL;
    Group.NumBarriers = 1;
    Group.pGlobalBarriers = &Barrier;
    List->Barrier(1, &Group);

    TransitionTexture(
        List.Get(),
        Target.GetNative(),
        PD3D12Convert::ToBarrierState(PTextureState::Inactive),
        PD3D12Convert::ToBarrierState(State));
    Target.State = State;

    // Targets must be initialized after activation, even if the first pass does not clear them.
    if (State != PTextureState::UnorderedAccess)
    {
        List->DiscardResource(Target.GetNative(), nullptr);
    }
}

void PCommandList::DeactivateTexture(PTextureHandle Texture)
{
    PTexture& Target = Device.GetTexture(Texture);
    PE_ASSERT(Target.State != PTextureState::Inactive);
    TransitionTexture(
        List.Get(),
        Target.GetNative(),
        PD3D12Convert::ToBarrierState(Target.State),
        PD3D12Convert::ToBarrierState(PTextureState::Inactive));
    Target.State = PTextureState::Inactive;
}

void PCommandList::UnorderedAccessBarrier(PTextureHandle Texture)
{
    const PTexture& Target = Device.GetTexture(Texture);
    PE_ASSERT(Target.State == PTextureState::UnorderedAccess);
    const PBarrierState State = PD3D12Convert::ToBarrierState(PTextureState::UnorderedAccess);
    TransitionTexture(List.Get(), Target.GetNative(), State, State);
}

void PCommandList::FinishBufferWrites(PBufferHandle Buffer)
{
    const PBuffer& Target = Device.GetBuffer(Buffer);
    PE_ASSERT(PEnumFlags::HasAll(Target.Desc.Usage, PBufferUsage::UnorderedAccess));
    TransitionBuffer(List.Get(), Target.GetNative(), BufferShaderWriteState, BufferReadState);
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

void PCommandList::SetRenderTargets(const PTextureHandle* Colors, int32 ColorCount, PTextureHandle Depth)
{
    PE_ASSERT(ColorCount >= 0 && ColorCount <= PGraphicsPipelineDesc::MaxColorTargets);
    PE_ASSERT(ColorCount > 0 || Depth.IsValid());

    D3D12_CPU_DESCRIPTOR_HANDLE ColorViews[PGraphicsPipelineDesc::MaxColorTargets] = {};
    for (int32 Index = 0; Index < ColorCount; ++Index)
    {
        const PTexture& Target = Device.GetTexture(Colors[Index]);
        PE_ASSERT(Target.State == PTextureState::RenderTarget);
        ColorViews[Index] = Device.RenderTargetHeap->GetCpuHandle(Target.RenderTargetIndex);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE DepthView = {};
    if (Depth.IsValid())
    {
        const PTexture& Target = Device.GetTexture(Depth);
        PE_ASSERT(Target.State == PTextureState::DepthWrite);
        DepthView = Device.DepthStencilHeap->GetCpuHandle(Target.DepthStencilIndex);
    }
    List->OMSetRenderTargets(
        static_cast<uint32>(ColorCount), ColorViews, FALSE, Depth.IsValid() ? &DepthView : nullptr);

    const PTextureDesc& Desc = Device.GetTexture(ColorCount > 0 ? Colors[0] : Depth).Desc;
    SetViewport(Desc.Width, Desc.Height);
}

void PCommandList::SetScissor(int32 X, int32 Y, int32 Width, int32 Height)
{
    const D3D12_RECT Scissor = {X, Y, X + Width, Y + Height};
    List->RSSetScissorRects(1, &Scissor);
}

void PCommandList::SetRawRenderTarget(PTextureHandle Color)
{
    const PTexture& Target = Device.GetTexture(Color);
    PE_ASSERT(Target.State == PTextureState::RenderTarget);
    PE_ASSERT(Target.RawRenderTargetIndex != PDevice::InvalidDescriptorIndex);
    const D3D12_CPU_DESCRIPTOR_HANDLE View = Device.RenderTargetHeap->GetCpuHandle(Target.RawRenderTargetIndex);
    List->OMSetRenderTargets(1, &View, FALSE, nullptr);
    SetViewport(Target.Desc.Width, Target.Desc.Height);
}

void PCommandList::ResetBindings()
{
    // A root signature that indexes the heap directly must be set after the heap.
    ID3D12DescriptorHeap* const Heap = Device.ResourceHeap->GetNative();
    List->SetDescriptorHeaps(1, &Heap);
    List->SetGraphicsRootSignature(Device.RootSignature.Get());
    List->SetComputeRootSignature(Device.RootSignature.Get());
}

void PCommandList::UploadBuffer(PBufferHandle Buffer, uint64 Offset, const void* Data, uint64 Size)
{
    PBuffer& Target = Device.GetBuffer(Buffer);
    PE_ASSERT(!Target.Desc.bCpuWritable);
    PE_ASSERT(Offset <= Target.Desc.Size && Size <= Target.Desc.Size - Offset);

    const PUploadAllocation Allocation = Device.AllocateUpload(Size, sizeof(uint32));
    std::memcpy(Allocation.Data, Data, Size);

    // The first access in a submission needs no barrier.
    if (Target.LastUploadFrame == Device.FrameNumber)
    {
        TransitionBuffer(List.Get(), Target.GetNative(), BufferReadState, BufferCopyState);
    }
    List->CopyBufferRegion(Target.GetNative(), Offset, Allocation.Resource, Allocation.Offset, Size);
    TransitionBuffer(List.Get(), Target.GetNative(), BufferCopyState, BufferReadState);
    Target.LastUploadFrame = Device.FrameNumber;
}

void PCommandList::CopyBuffer(
    PBufferHandle Dest, uint64 DestOffset, PBufferHandle Source, uint64 SourceOffset, uint64 Size)
{
    const PBuffer& Target = Device.GetBuffer(Dest);
    const PBuffer& Origin = Device.GetBuffer(Source);
    PE_ASSERT(Dest != Source && !Target.Desc.bCpuWritable && !Origin.Desc.bCpuReadable);
    PE_ASSERT(DestOffset <= Target.Desc.Size && Size <= Target.Desc.Size - DestOffset);
    PE_ASSERT(SourceOffset <= Origin.Desc.Size && Size <= Origin.Desc.Size - SourceOffset);

    TransitionBuffer(List.Get(), Origin.GetNative(), BufferAnyState, BufferCopySourceState);
    TransitionBuffer(List.Get(), Target.GetNative(), BufferAnyState, BufferCopyState);
    List->CopyBufferRegion(Target.GetNative(), DestOffset, Origin.GetNative(), SourceOffset, Size);
    TransitionBuffer(List.Get(), Origin.GetNative(), BufferCopySourceState, BufferAnyState);
    TransitionBuffer(List.Get(), Target.GetNative(), BufferCopyState, BufferAnyState);
}

void PCommandList::UploadTexture(PTextureHandle Texture, int32 Mip, const void* Data, int32 RowPitch)
{
    Transition(Texture, PTextureState::CopyDest);
    const PTexture& Target = Device.GetTexture(Texture);
    PE_ASSERT(Mip >= 0 && Mip < Target.Desc.MipCount);
    PE_ASSERT(!Target.Desc.bCube);

    const uint32 Subresource = static_cast<uint32>(Mip);
    const D3D12_RESOURCE_DESC Desc = Target.GetNative()->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT Footprint = {};
    uint32 RowCount = 0;
    uint64 RowSize = 0;
    uint64 TotalSize = 0;
    Device.GetNative()->GetCopyableFootprints(&Desc, Subresource, 1, 0, &Footprint, &RowCount, &RowSize, &TotalSize);
    PE_ASSERT(RowPitch >= 0 && static_cast<uint64>(RowPitch) >= RowSize);

    const PUploadAllocation Allocation = Device.AllocateUpload(TotalSize, PDevice::TextureDataAlignment);
    uint8* Destination = static_cast<uint8*>(Allocation.Data);
    const uint8* Source = static_cast<const uint8*>(Data);
    for (uint32 Row = 0; Row < RowCount; ++Row)
    {
        std::memcpy(Destination, Source, RowSize);
        Destination += Footprint.Footprint.RowPitch;
        Source += RowPitch;
    }

    D3D12_TEXTURE_COPY_LOCATION CopyDestination = {};
    CopyDestination.pResource = Target.GetNative();
    CopyDestination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    CopyDestination.SubresourceIndex = Subresource;

    D3D12_TEXTURE_COPY_LOCATION CopySource = {};
    CopySource.pResource = Allocation.Resource;
    CopySource.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    CopySource.PlacedFootprint = Footprint;
    CopySource.PlacedFootprint.Offset = Allocation.Offset;
    List->CopyTextureRegion(&CopyDestination, 0, 0, 0, &CopySource, nullptr);
}

void PCommandList::SetPipeline(PPipelineHandle Pipeline)
{
    List->SetPipelineState(Device.GetGraphicsPipeline(Pipeline).GetNative());
    List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

void PCommandList::SetComputePipeline(PComputePipelineHandle Pipeline)
{
    List->SetPipelineState(Device.GetComputePipeline(Pipeline).GetNative());
}

void PCommandList::SetFrameConstants(uint64 GpuAddress)
{
    List->SetGraphicsRootConstantBufferView(PRootSignature::FrameConstantsParameter, GpuAddress);
    List->SetComputeRootConstantBufferView(PRootSignature::FrameConstantsParameter, GpuAddress);
}

void PCommandList::SetViewConstants(uint64 GpuAddress)
{
    List->SetGraphicsRootConstantBufferView(PRootSignature::ViewConstantsParameter, GpuAddress);
    List->SetComputeRootConstantBufferView(PRootSignature::ViewConstantsParameter, GpuAddress);
}

void PCommandList::SetPassConstants(uint64 GpuAddress)
{
    List->SetGraphicsRootConstantBufferView(PRootSignature::PassConstantsParameter, GpuAddress);
    List->SetComputeRootConstantBufferView(PRootSignature::PassConstantsParameter, GpuAddress);
}

void PCommandList::SetVertexBuffer(int32 Stream, PBufferHandle Buffer)
{
    PE_ASSERT(Stream >= 0 && Stream < PVertexLayout::MaxStreams);
    const PBuffer& Vertices = Device.GetBuffer(Buffer);
    const PBufferDesc& Desc = Vertices.GetDesc();
    PE_ASSERT(Desc.Stride > 0);

    D3D12_VERTEX_BUFFER_VIEW View = {};
    View.BufferLocation = Vertices.GetGpuAddress();
    View.SizeInBytes = static_cast<uint32>(Desc.Size);
    View.StrideInBytes = Desc.Stride;
    List->IASetVertexBuffers(static_cast<uint32>(Stream), 1, &View);
}

void PCommandList::SetIndexBuffer(PBufferHandle Buffer)
{
    const PBuffer& Indices = Device.GetBuffer(Buffer);
    const PBufferDesc& Desc = Indices.GetDesc();
    PE_ASSERT(Desc.Stride == sizeof(uint16) || Desc.Stride == sizeof(uint32));

    D3D12_INDEX_BUFFER_VIEW View = {};
    View.BufferLocation = Indices.GetGpuAddress();
    View.SizeInBytes = static_cast<uint32>(Desc.Size);
    View.Format = Desc.Stride == sizeof(uint16) ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
    List->IASetIndexBuffer(&View);
}

void PCommandList::Dispatch(int32 GroupCountX, int32 GroupCountY, int32 GroupCountZ)
{
    List->Dispatch(GroupCountX, GroupCountY, GroupCountZ);
}

void PCommandList::Draw(int32 VertexCount, int32 InstanceCount, int32 FirstVertex)
{
    List->DrawInstanced(VertexCount, InstanceCount, FirstVertex, 0);
}

void PCommandList::DrawIndexed(int32 IndexCount, int32 InstanceCount, int32 FirstIndex, int32 BaseVertex)
{
    List->DrawIndexedInstanced(IndexCount, InstanceCount, FirstIndex, BaseVertex, 0);
}

void PCommandList::BeginMarker(PStringView Name)
{
    // PIX and RenderDoc read metadata 0 as UTF-16 text.
    constexpr uint32 Utf16Metadata = 0;
    const PWideString WideName(Name);
    const uint32 Size = static_cast<uint32>((WideName.Length() + 1) * sizeof(wchar_t));
    List->BeginEvent(Utf16Metadata, WideName.CStr(), Size);
    ++MarkerDepth;
}

void PCommandList::EndMarker()
{
    PE_ASSERT(MarkerDepth > 0);
    --MarkerDepth;
    List->EndEvent();
}

int32 PCommandList::WriteTimestamp()
{
    int32& Count = Device.Frames[Device.FrameIndex].TimestampCount;
    if (Count == PDevice::MaxTimestampCount)
    {
        return IndexNone;
    }
    List->EndQuery(Device.TimestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<uint32>(Count));
    return Count++;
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
    PE_ASSERT(MarkerDepth == 0);
    PE_CHECK_HR(List->Close());
}

void PCommandList::SetViewport(int32 Width, int32 Height)
{
    const D3D12_VIEWPORT Viewport = {0.0f, 0.0f, static_cast<float>(Width), static_cast<float>(Height), 0.0f, 1.0f};
    const D3D12_RECT Scissor = {0, 0, Width, Height};
    List->RSSetViewports(1, &Viewport);
    List->RSSetScissorRects(1, &Scissor);
}

void PCommandList::SetGraphicsDrawConstantValues(const void* Values, uint32 Count)
{
    List->SetGraphicsRoot32BitConstants(PRootSignature::DrawConstantsParameter, Count, Values, 0);
}

void PCommandList::SetComputeDrawConstantValues(const void* Values, uint32 Count)
{
    List->SetComputeRoot32BitConstants(PRootSignature::DrawConstantsParameter, Count, Values, 0);
}
