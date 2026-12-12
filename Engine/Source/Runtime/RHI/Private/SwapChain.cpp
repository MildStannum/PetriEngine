#include "RHI/SwapChain.h"

#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "D3D12Common.h"
#include "RHI/CommandList.h"
#include "RHI/CommandQueue.h"
#include "RHI/Device.h"

#include <algorithm>

namespace
{
// The flip model rejects sRGB buffers, so only the view is sRGB.
constexpr DXGI_FORMAT BackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr DXGI_FORMAT BackBufferViewFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

struct PBarrierState
{
    D3D12_BARRIER_SYNC Sync;
    D3D12_BARRIER_ACCESS Access;
    D3D12_BARRIER_LAYOUT Layout;
};

constexpr PBarrierState PresentState = {
    D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS, D3D12_BARRIER_LAYOUT_PRESENT};
constexpr PBarrierState RenderTargetState = {
    D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET, D3D12_BARRIER_LAYOUT_RENDER_TARGET};

void TransitionBackBuffer(
    PCommandList& List, ID3D12Resource* BackBuffer, const PBarrierState& Before, const PBarrierState& After)
{
    D3D12_TEXTURE_BARRIER Barrier = {};
    Barrier.SyncBefore = Before.Sync;
    Barrier.SyncAfter = After.Sync;
    Barrier.AccessBefore = Before.Access;
    Barrier.AccessAfter = After.Access;
    Barrier.LayoutBefore = Before.Layout;
    Barrier.LayoutAfter = After.Layout;
    Barrier.pResource = BackBuffer;
    Barrier.Subresources.IndexOrFirstMipLevel = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

    D3D12_BARRIER_GROUP Group = {};
    Group.Type = D3D12_BARRIER_TYPE_TEXTURE;
    Group.NumBarriers = 1;
    Group.pTextureBarriers = &Barrier;
    List.GetNative()->Barrier(1, &Group);
}

D3D12_CPU_DESCRIPTOR_HANDLE GetRenderTargetView(const PDevice& Device, ID3D12DescriptorHeap* Heap, uint32 Index)
{
    const uint32 Stride = Device.GetNative()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_CPU_DESCRIPTOR_HANDLE Handle = Heap->GetCPUDescriptorHandleForHeapStart();
    Handle.ptr += static_cast<SIZE_T>(Index) * Stride;
    return Handle;
}

bool IsTearingSupported(IDXGIFactory7* Factory)
{
    BOOL bSupported = FALSE;
    return SUCCEEDED(
               Factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &bSupported, sizeof(bSupported))) &&
           bSupported;
}

UINT GetSwapChainFlags(bool bTearingSupported)
{
    return bTearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
}
}

PSwapChain::PSwapChain(PDevice& InDevice, const PSwapChainDesc& Desc)
    : Device(InDevice),
      Width(std::max(Desc.Width, 1)),
      Height(std::max(Desc.Height, 1)),
      bVSync(Desc.bVSync),
      bTearingSupported(IsTearingSupported(InDevice.GetFactory()))
{
    DXGI_SWAP_CHAIN_DESC1 NativeDesc = {};
    NativeDesc.Width = Width;
    NativeDesc.Height = Height;
    NativeDesc.Format = BackBufferFormat;
    NativeDesc.SampleDesc.Count = 1;
    NativeDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    NativeDesc.BufferCount = BackBufferCount;
    NativeDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    NativeDesc.Flags = GetSwapChainFlags(bTearingSupported);

    const HWND Window = static_cast<HWND>(Desc.WindowHandle);
    PComPtr<IDXGISwapChain1> Created;
    PE_CHECK_HR(Device.GetFactory()->CreateSwapChainForHwnd(
        Device.GetGraphicsQueue().GetNative(), Window, &NativeDesc, nullptr, nullptr, Created.GetAddressOf()));
    PE_CHECK_HR(Created->QueryInterface(IID_PPV_ARGS(SwapChain.GetAddressOf())));
    PE_CHECK_HR(Device.GetFactory()->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER));

    D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = {};
    HeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    HeapDesc.NumDescriptors = BackBufferCount;
    PE_CHECK_HR(Device.GetNative()->CreateDescriptorHeap(&HeapDesc, IID_PPV_ARGS(RenderTargetViewHeap.GetAddressOf())));
    RenderTargetViewHeap->SetName(L"BackBuffer RTV Heap");

    CreateBackBufferViews();
}

PSwapChain::~PSwapChain()
{
    Device.GetGraphicsQueue().WaitIdle();
}

void PSwapChain::Resize(int32 NewWidth, int32 NewHeight)
{
    NewWidth = std::max(NewWidth, 1);
    NewHeight = std::max(NewHeight, 1);
    if (NewWidth == Width && NewHeight == Height)
    {
        return;
    }

    // ResizeBuffers() fails while the GPU or this class still uses a back buffer.
    Device.GetGraphicsQueue().WaitIdle();
    for (PComPtr<ID3D12Resource>& BackBuffer : BackBuffers)
    {
        BackBuffer.Reset();
    }
    PE_CHECK_HR(SwapChain->ResizeBuffers(
        BackBufferCount, NewWidth, NewHeight, BackBufferFormat, GetSwapChainFlags(bTearingSupported)));
    Width = NewWidth;
    Height = NewHeight;
    CreateBackBufferViews();
}

int32 PSwapChain::GetWidth() const
{
    return Width;
}

int32 PSwapChain::GetHeight() const
{
    return Height;
}

void PSwapChain::SetVSync(bool bEnable)
{
    bVSync = bEnable;
}

void PSwapChain::BeginRender(PCommandList& List, const PLinearColor& ClearColor)
{
    const uint32 Index = SwapChain->GetCurrentBackBufferIndex();
    TransitionBackBuffer(List, BackBuffers[Index].Get(), PresentState, RenderTargetState);

    ID3D12GraphicsCommandList7* NativeList = List.GetNative();
    const D3D12_CPU_DESCRIPTOR_HANDLE View = GetRenderTargetView(Device, RenderTargetViewHeap.Get(), Index);
    const float Color[] = {ClearColor.R, ClearColor.G, ClearColor.B, ClearColor.A};
    NativeList->ClearRenderTargetView(View, Color, 0, nullptr);
    NativeList->OMSetRenderTargets(1, &View, FALSE, nullptr);

    const D3D12_VIEWPORT Viewport = {0.0f, 0.0f, static_cast<float>(Width), static_cast<float>(Height), 0.0f, 1.0f};
    const D3D12_RECT Scissor = {0, 0, Width, Height};
    NativeList->RSSetViewports(1, &Viewport);
    NativeList->RSSetScissorRects(1, &Scissor);
}

void PSwapChain::EndRender(PCommandList& List)
{
    const uint32 Index = SwapChain->GetCurrentBackBufferIndex();
    TransitionBackBuffer(List, BackBuffers[Index].Get(), RenderTargetState, PresentState);
}

void PSwapChain::Present()
{
    const UINT Flags = !bVSync && bTearingSupported ? DXGI_PRESENT_ALLOW_TEARING : 0;
    const HRESULT Result = SwapChain->Present(bVSync ? 1 : 0, Flags);
    if (Result == DXGI_ERROR_DEVICE_REMOVED || Result == DXGI_ERROR_DEVICE_RESET)
    {
        Device.ReportDeviceRemoved();
    }
    PE_CHECK_HR(Result);
}

IDXGISwapChain4* PSwapChain::GetNative() const
{
    return SwapChain.Get();
}

void PSwapChain::CreateBackBufferViews()
{
    D3D12_RENDER_TARGET_VIEW_DESC ViewDesc = {};
    ViewDesc.Format = BackBufferViewFormat;
    ViewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

    for (int32 Index = 0; Index < BackBufferCount; ++Index)
    {
        PE_CHECK_HR(SwapChain->GetBuffer(Index, IID_PPV_ARGS(BackBuffers[Index].GetAddressOf())));
        BackBuffers[Index]->SetName(PWideString(PString::Format("BackBuffer {}", Index)).CStr());
        Device.GetNative()->CreateRenderTargetView(
            BackBuffers[Index].Get(), &ViewDesc, GetRenderTargetView(Device, RenderTargetViewHeap.Get(), Index));
    }
}
