#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/LinearColor.h"
#include "RHI/ComPtr.h"

class PCommandList;
class PDevice;
struct ID3D12DescriptorHeap;
struct ID3D12Resource;
struct IDXGISwapChain4;

struct PSwapChainDesc
{
    // HWND.
    void* WindowHandle = nullptr;
    int32 Width = 0;
    int32 Height = 0;
    bool bVSync = true;
};

class PSwapChain
{
public:
    static constexpr int32 BackBufferCount = 3;

    PSwapChain(PDevice& Device, const PSwapChainDesc& Desc);
    ~PSwapChain();

    PSwapChain(const PSwapChain&) = delete;
    PSwapChain& operator=(const PSwapChain&) = delete;

    // Waits for the GPU if the size changes. Call it outside BeginFrame() and EndFrame().
    void Resize(int32 NewWidth, int32 NewHeight);
    int32 GetWidth() const;
    int32 GetHeight() const;

    void SetVSync(bool bEnable);

    void BeginRender(PCommandList& List, const PLinearColor& ClearColor);
    void EndRender(PCommandList& List);
    void Present();

    IDXGISwapChain4* GetNative() const;

private:
    void CreateBackBufferViews();

    PDevice& Device;
    PComPtr<IDXGISwapChain4> SwapChain;
    PComPtr<ID3D12DescriptorHeap> RenderTargetViewHeap;
    PComPtr<ID3D12Resource> BackBuffers[BackBufferCount];
    int32 Width = 0;
    int32 Height = 0;
    bool bVSync = true;
    bool bTearingSupported = false;
};
