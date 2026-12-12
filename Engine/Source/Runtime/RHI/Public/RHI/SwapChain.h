#pragma once

#include "Core/CoreTypes.h"
#include "RHI/ComPtr.h"
#include "RHI/Texture.h"

class PDevice;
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

    // Returns true if the size changed, which waits for the GPU and replaces the back buffers.
    // Call it outside BeginFrame() and EndFrame().
    bool Resize(int32 NewWidth, int32 NewHeight);
    int32 GetWidth() const;
    int32 GetHeight() const;

    void SetVSync(bool bEnable);

    // Changes after Present() and Resize().
    PTextureHandle GetCurrentBackBuffer() const;

    // The current back buffer must be in the Common state.
    void Present();

    IDXGISwapChain4* GetNative() const;

private:
    void AddBackBuffers();
    void DestroyBackBuffers();

    PDevice& Device;
    PComPtr<IDXGISwapChain4> SwapChain;
    PTextureHandle BackBuffers[BackBufferCount];
    int32 Width = 0;
    int32 Height = 0;
    bool bVSync = true;
    bool bTearingSupported = false;
};
