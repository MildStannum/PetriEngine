#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "RHI/ComPtr.h"

#include <atomic>

class PCommandList;
class PCommandQueue;
struct ID3D12CommandAllocator;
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
    struct PFrame
    {
        PComPtr<ID3D12CommandAllocator> Allocator;
        uint64 FenceValue = 0;
    };

    void EnableDebugLayer();
    void EnableDred();
    void SelectAdapter();
    void RegisterDebugCallback();
    void UnregisterDebugCallback();
    void CreateFrames();

    PComPtr<IDXGIFactory7> Factory;
    PComPtr<IDXGIAdapter4> Adapter;
    PComPtr<ID3D12Device10> Device;
    PUniquePtr<PCommandQueue> GraphicsQueue;
    PUniquePtr<PCommandList> CommandList;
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
