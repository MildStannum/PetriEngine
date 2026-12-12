#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "RHI/ComPtr.h"

#include <atomic>

struct ID3D12Device10;
struct IDXGIAdapter4;
struct IDXGIFactory7;

struct PDeviceDesc
{
    bool bEnableDebugLayer = PE_BUILD_DEBUG;
};

class PDevice
{
public:
    explicit PDevice(const PDeviceDesc& Desc);
    ~PDevice();

    PDevice(const PDevice&) = delete;
    PDevice& operator=(const PDevice&) = delete;

    ID3D12Device10* GetNative() const;
    IDXGIFactory7* GetFactory() const;
    IDXGIAdapter4* GetAdapter() const;

    const PString& GetAdapterName() const;
    bool IsDebugLayerEnabled() const;
    bool SupportsEnhancedBarriers() const;

    // Warnings and errors reported by the debug layer.
    int32 GetDebugMessageCount() const;

private:
    void EnableDebugLayer();
    void SelectAdapter();
    void RegisterDebugCallback();
    void UnregisterDebugCallback();

    PComPtr<IDXGIFactory7> Factory;
    PComPtr<IDXGIAdapter4> Adapter;
    PComPtr<ID3D12Device10> Device;
    PString AdapterName;
    std::atomic<int32> DebugMessageCount = 0;
    uint32 DebugCallbackCookie = 0;
    bool bDebugLayerEnabled = false;
    bool bEnhancedBarriers = false;
};
