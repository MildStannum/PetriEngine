#include "RHI/SwapChain.h"

#include "Core/Containers/String.h"
#include "Core/Platform/HResult.h"
#include "D3D12Common.h"
#include "RHI/CommandQueue.h"
#include "RHI/Device.h"

#include <algorithm>
#include <utility>

namespace
{
// The flip model rejects sRGB buffers, so only the main view is sRGB.
constexpr DXGI_FORMAT BackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr PPixelFormat BackBufferViewFormat = PPixelFormat::R8G8B8A8UnormSrgb;
constexpr PPixelFormat BackBufferRawViewFormat = PPixelFormat::R8G8B8A8Unorm;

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

    AddBackBuffers();
}

PSwapChain::~PSwapChain()
{
    Device.GetGraphicsQueue().WaitIdle();
    DestroyBackBuffers();
}

bool PSwapChain::Resize(int32 NewWidth, int32 NewHeight)
{
    NewWidth = std::max(NewWidth, 1);
    NewHeight = std::max(NewHeight, 1);
    if (NewWidth == Width && NewHeight == Height)
    {
        return false;
    }

    // ResizeBuffers() fails while the GPU or this class still uses a back buffer.
    Device.GetGraphicsQueue().WaitIdle();
    DestroyBackBuffers();
    PE_CHECK_HR(SwapChain->ResizeBuffers(
        BackBufferCount, NewWidth, NewHeight, BackBufferFormat, GetSwapChainFlags(bTearingSupported)));
    Width = NewWidth;
    Height = NewHeight;
    AddBackBuffers();
    return true;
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

PTextureHandle PSwapChain::GetCurrentBackBuffer() const
{
    return BackBuffers[SwapChain->GetCurrentBackBufferIndex()];
}

void PSwapChain::Present()
{
    PE_ASSERT(Device.GetTexture(GetCurrentBackBuffer()).GetState() == PTextureState::Common);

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

void PSwapChain::AddBackBuffers()
{
    PTextureDesc Desc;
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.Format = BackBufferViewFormat;
    Desc.Usage = PTextureUsage::RenderTarget;

    for (int32 Index = 0; Index < BackBufferCount; ++Index)
    {
        PComPtr<ID3D12Resource> Resource;
        PE_CHECK_HR(SwapChain->GetBuffer(Index, IID_PPV_ARGS(Resource.GetAddressOf())));
        BackBuffers[Index] = Device.AddTexture(std::move(Resource), Desc, PString::Format("BackBuffer {}", Index));
        Device.AddRawRenderTargetView(BackBuffers[Index], BackBufferRawViewFormat);
    }
}

void PSwapChain::DestroyBackBuffers()
{
    for (const PTextureHandle BackBuffer : BackBuffers)
    {
        Device.DestroyTextureNow(BackBuffer);
    }
}
