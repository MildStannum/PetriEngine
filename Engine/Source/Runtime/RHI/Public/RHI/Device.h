#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/HandlePool.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "RHI/ComPtr.h"
#include "RHI/Texture.h"

#include <atomic>

class PCommandList;
class PCommandQueue;
class PDescriptorHeap;
struct ID3D12CommandAllocator;
struct ID3D12DescriptorHeap;
struct ID3D12Device10;
struct IDXGIAdapter4;
struct IDXGIFactory7;

struct PDeviceDesc
{
    bool bEnableDebugLayer = PE_BUILD_DEBUG;

    // Records which commands finished, for the log when the GPU device is removed.
    bool bEnableDred = true;
};

class PDevice
{
public:
    // Frames the CPU may record ahead of the GPU.
    static constexpr int32 FrameCount = 2;

    static constexpr int32 ResourceDescriptorCount = 65536;
    static constexpr int32 RenderTargetDescriptorCount = 1024;
    static constexpr int32 DepthStencilDescriptorCount = 256;
    static constexpr uint32 InvalidDescriptorIndex = 0xFFFFFFFF;

    explicit PDevice(const PDeviceDesc& Desc);
    ~PDevice();

    PDevice(const PDevice&) = delete;
    PDevice& operator=(const PDevice&) = delete;

    PCommandQueue& GetGraphicsQueue();

    // Waits until the GPU finishes the frame recorded FrameCount frames ago, then opens the command list.
    PCommandList& BeginFrame();
    void EndFrame();

    // From 0 to FrameCount - 1.
    int32 GetFrameIndex() const;

    // Create and destroy resources only on the thread that runs the frames.
    PTextureHandle CreateTexture(const PTextureDesc& Desc, PStringView Name);

    // The handle becomes invalid at once. The memory is released when the GPU finishes the current frame.
    void DestroyTexture(PTextureHandle Handle);

    // The result is valid until the next texture is created.
    PTexture& GetTexture(PTextureHandle Handle);

    // Returns nullptr if the texture was destroyed.
    PTexture* FindTexture(PTextureHandle Handle);

    // The only heap that shaders can see.
    ID3D12DescriptorHeap* GetResourceDescriptorHeap() const;

    // Logs the reason and the DRED records, then terminates the process.
    [[noreturn]] void ReportDeviceRemoved();

    ID3D12Device10* GetNative() const;
    IDXGIFactory7* GetFactory() const;
    IDXGIAdapter4* GetAdapter() const;

    const PString& GetAdapterName() const;
    bool IsDebugLayerEnabled() const;
    bool SupportsEnhancedBarriers() const;

    // Warnings and errors reported by the debug layer.
    int32 GetDebugMessageCount() const;

private:
    friend class PCommandList;
    friend class PSwapChain;

    struct PFrame
    {
        PComPtr<ID3D12CommandAllocator> Allocator;
        uint64 FenceValue = 0;

        // Destroyed textures that the GPU may still use.
        PArray<PTexture> PendingTextures;
    };

    void EnableDebugLayer();
    void EnableDred();
    void SelectAdapter();
    void RegisterDebugCallback();
    void UnregisterDebugCallback();
    void CreateFrames();

    // Creates the views for an existing resource and adds it to the pool.
    PTextureHandle AddTexture(PComPtr<ID3D12Resource> Resource, const PTextureDesc& Desc, PStringView Name);

    // For textures the GPU no longer uses.
    void DestroyTextureNow(PTextureHandle Handle);
    void FreeDescriptors(const PTexture& Texture);
    void ReleasePendingTextures(PFrame& Frame);

    PComPtr<IDXGIFactory7> Factory;
    PComPtr<IDXGIAdapter4> Adapter;
    PComPtr<ID3D12Device10> Device;
    PUniquePtr<PCommandQueue> GraphicsQueue;
    PUniquePtr<PCommandList> CommandList;
    PUniquePtr<PDescriptorHeap> ResourceHeap;
    PUniquePtr<PDescriptorHeap> RenderTargetHeap;
    PUniquePtr<PDescriptorHeap> DepthStencilHeap;
    PHandlePool<PTexture> Textures;
    PFrame Frames[FrameCount];
    int32 FrameIndex = 0;
    PString AdapterName;
    std::atomic<int32> DebugMessageCount = 0;
    uint32 DebugCallbackCookie = 0;
    bool bDebugLayerEnabled = false;
    bool bDredEnabled = false;
    bool bEnhancedBarriers = false;
    bool bInFrame = false;
};
