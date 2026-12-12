#include "RHI/Device.h"

#include "Core/Containers/Array.h"
#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "Core/Platform/PlatformDebug.h"
#include "D3D12Common.h"
#include "RHI/RHILog.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")

namespace
{
constexpr D3D_FEATURE_LEVEL MinFeatureLevel = D3D_FEATURE_LEVEL_12_0;

struct PAdapterFeatures
{
    D3D_SHADER_MODEL ShaderModel = D3D_SHADER_MODEL_5_1;
    D3D12_RESOURCE_BINDING_TIER BindingTier = D3D12_RESOURCE_BINDING_TIER_1;
    bool bEnhancedBarriers = false;
};

D3D_SHADER_MODEL GetHighestShaderModel(ID3D12Device* Device)
{
    // The query fails for models newer than the runtime knows, so step down.
    for (int32 Model = D3D_HIGHEST_SHADER_MODEL; Model >= D3D_SHADER_MODEL_6_0; --Model)
    {
        D3D12_FEATURE_DATA_SHADER_MODEL Data = {static_cast<D3D_SHADER_MODEL>(Model)};
        if (SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &Data, sizeof(Data))))
        {
            return Data.HighestShaderModel;
        }
    }
    return D3D_SHADER_MODEL_5_1;
}

PAdapterFeatures GetFeatures(ID3D12Device* Device)
{
    PAdapterFeatures Features;
    Features.ShaderModel = GetHighestShaderModel(Device);

    D3D12_FEATURE_DATA_D3D12_OPTIONS Options = {};
    if (SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &Options, sizeof(Options))))
    {
        Features.BindingTier = Options.ResourceBindingTier;
    }

    // Fails on runtimes without enhanced barriers.
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 Options12 = {};
    if (SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &Options12, sizeof(Options12))))
    {
        Features.bEnhancedBarriers = Options12.EnhancedBarriersSupported;
    }
    return Features;
}

PString ToString(D3D_SHADER_MODEL Model)
{
    return PString::Format("{}.{}", Model >> 4, Model & 0xF);
}

// Returns an empty string if the adapter is usable.
PString GetRejectReason(IDXGIAdapter4* Adapter, const DXGI_ADAPTER_DESC3& Desc)
{
    if (Desc.Flags & DXGI_ADAPTER_FLAG3_SOFTWARE)
    {
        return "software adapter";
    }

    PComPtr<ID3D12Device> Device;
    const HRESULT Result = D3D12CreateDevice(Adapter, MinFeatureLevel, IID_PPV_ARGS(Device.GetAddressOf()));
    if (FAILED(Result))
    {
        return PString::Format("no feature level 12_0 device (0x{:08X})", static_cast<uint32>(Result));
    }

    const PAdapterFeatures Features = GetFeatures(Device.Get());
    if (Features.ShaderModel < D3D_SHADER_MODEL_6_6)
    {
        return PString::Format("shader model {} is below 6.6", ToString(Features.ShaderModel));
    }
    if (Features.BindingTier < D3D12_RESOURCE_BINDING_TIER_3)
    {
        return PString::Format("resource binding tier {} is below 3", static_cast<int32>(Features.BindingTier));
    }
    return PString();
}

void CALLBACK OnDebugMessage(
    D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY Severity, D3D12_MESSAGE_ID, LPCSTR Description, void* Context)
{
    const bool bError = Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION || Severity == D3D12_MESSAGE_SEVERITY_ERROR;
    if (!bError && Severity != D3D12_MESSAGE_SEVERITY_WARNING)
    {
        return;
    }
    ++*static_cast<std::atomic<int32>*>(Context);

    if (!bError)
    {
        PE_LOG(LogRHI, Warning, "{}", Description);
        return;
    }
    PE_LOG(LogRHI, Error, "{}", Description);
    if (PPlatformDebug::IsDebuggerAttached())
    {
        // The offending call is on the stack.
        PE_DEBUG_BREAK();
    }
}

void LogLiveObjects()
{
    PComPtr<IDXGIDebug1> Debug;
    PComPtr<IDXGIInfoQueue> InfoQueue;
    if (FAILED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(Debug.GetAddressOf()))) ||
        FAILED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(InfoQueue.GetAddressOf()))))
    {
        PE_LOG(LogRHI, Warning, "Live object report is unavailable");
        return;
    }

    // The report is written to the queue, so whatever is left in it afterwards is the report.
    InfoQueue->ClearStoredMessages(DXGI_DEBUG_ALL);
    Debug->ReportLiveObjects(
        DXGI_DEBUG_ALL, static_cast<DXGI_DEBUG_RLO_FLAGS>(DXGI_DEBUG_RLO_DETAIL | DXGI_DEBUG_RLO_IGNORE_INTERNAL));

    const uint64 MessageCount = InfoQueue->GetNumStoredMessages(DXGI_DEBUG_ALL);
    for (uint64 Index = 0; Index < MessageCount; ++Index)
    {
        SIZE_T Size = 0;
        if (FAILED(InfoQueue->GetMessage(DXGI_DEBUG_ALL, Index, nullptr, &Size)))
        {
            continue;
        }
        PArray<uint8> Buffer;
        Buffer.SetNum(static_cast<int32>(Size));
        auto* Message = reinterpret_cast<DXGI_INFO_QUEUE_MESSAGE*>(Buffer.GetData());
        if (SUCCEEDED(InfoQueue->GetMessage(DXGI_DEBUG_ALL, Index, Message, &Size)))
        {
            PE_LOG(LogRHI, Warning, "{}", Message->pDescription);
        }
    }
}
}

PDevice::PDevice(const PDeviceDesc& Desc)
{
    if (Desc.bEnableDebugLayer)
    {
        EnableDebugLayer();
    }

    PE_CHECK_HR(
        CreateDXGIFactory2(bDebugLayerEnabled ? DXGI_CREATE_FACTORY_DEBUG : 0, IID_PPV_ARGS(Factory.GetAddressOf())));
    SelectAdapter();

    const HRESULT Result = D3D12CreateDevice(Adapter.Get(), MinFeatureLevel, IID_PPV_ARGS(Device.GetAddressOf()));
    if (FAILED(Result))
    {
        PE_LOG(
            LogRHI,
            Fatal,
            "Failed to create ID3D12Device10 (0x{:08X}). Windows 11 22H2 or later is required.",
            static_cast<uint32>(Result));
    }

    if (bDebugLayerEnabled)
    {
        RegisterDebugCallback();
    }

    const PAdapterFeatures Features = GetFeatures(Device.Get());
    bEnhancedBarriers = Features.bEnhancedBarriers;

    DXGI_ADAPTER_DESC3 AdapterDesc = {};
    PE_CHECK_HR(Adapter->GetDesc3(&AdapterDesc));
    AdapterName = PWideString::ToUtf8(AdapterDesc.Description);

    PE_LOG(LogRHI, Info, "Adapter: {}, {} MB", AdapterName, AdapterDesc.DedicatedVideoMemory / (1024 * 1024));
    PE_LOG(LogRHI, Info, "Debug layer: {}", bDebugLayerEnabled ? "on" : "off");
    PE_LOG(LogRHI, Info, "Shader model: {}", ToString(Features.ShaderModel));
    PE_LOG(LogRHI, Info, "Resource binding tier: {}", static_cast<int32>(Features.BindingTier));
    PE_LOG(LogRHI, Info, "Enhanced barriers: {}", bEnhancedBarriers ? "yes" : "no");
}

PDevice::~PDevice()
{
    UnregisterDebugCallback();
    Device.Reset();
    Adapter.Reset();
    Factory.Reset();

    if (bDebugLayerEnabled)
    {
        LogLiveObjects();
    }
}

ID3D12Device10* PDevice::GetNative() const
{
    return Device.Get();
}

IDXGIFactory7* PDevice::GetFactory() const
{
    return Factory.Get();
}

IDXGIAdapter4* PDevice::GetAdapter() const
{
    return Adapter.Get();
}

const PString& PDevice::GetAdapterName() const
{
    return AdapterName;
}

bool PDevice::IsDebugLayerEnabled() const
{
    return bDebugLayerEnabled;
}

bool PDevice::SupportsEnhancedBarriers() const
{
    return bEnhancedBarriers;
}

int32 PDevice::GetDebugMessageCount() const
{
    return DebugMessageCount;
}

void PDevice::EnableDebugLayer()
{
    PComPtr<ID3D12Debug> Debug;
    const HRESULT Result = D3D12GetDebugInterface(IID_PPV_ARGS(Debug.GetAddressOf()));
    if (FAILED(Result))
    {
        PE_LOG(
            LogRHI,
            Warning,
            "Debug layer is unavailable (0x{:08X}). Install the Graphics Tools optional feature.",
            static_cast<uint32>(Result));
        return;
    }
    Debug->EnableDebugLayer();
    bDebugLayerEnabled = true;
}

void PDevice::SelectAdapter()
{
    for (uint32 Index = 0;; ++Index)
    {
        PComPtr<IDXGIAdapter4> Candidate;
        const HRESULT Result = Factory->EnumAdapterByGpuPreference(
            Index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(Candidate.GetAddressOf()));
        if (Result == DXGI_ERROR_NOT_FOUND)
        {
            break;
        }
        PE_CHECK_HR(Result);

        DXGI_ADAPTER_DESC3 Desc = {};
        PE_CHECK_HR(Candidate->GetDesc3(&Desc));
        const PString Reason = GetRejectReason(Candidate.Get(), Desc);
        if (Reason.IsEmpty())
        {
            Adapter = std::move(Candidate);
            return;
        }
        PE_LOG(LogRHI, Info, "Skipped adapter {}: {}", PWideString::ToUtf8(Desc.Description), Reason);
    }
    PE_LOG(LogRHI, Fatal, "No adapter supports feature level 12_0, shader model 6.6, and resource binding tier 3");
}

void PDevice::RegisterDebugCallback()
{
    PComPtr<ID3D12InfoQueue1> InfoQueue;
    DWORD Cookie = 0;
    HRESULT Result = Device->QueryInterface(IID_PPV_ARGS(InfoQueue.GetAddressOf()));
    if (SUCCEEDED(Result))
    {
        Result = InfoQueue->RegisterMessageCallback(
            &OnDebugMessage, D3D12_MESSAGE_CALLBACK_FLAG_NONE, &DebugMessageCount, &Cookie);
    }
    if (FAILED(Result))
    {
        PE_LOG(LogRHI, Warning, "Failed to register the debug layer callback (0x{:08X})", static_cast<uint32>(Result));
        return;
    }
    DebugCallbackCookie = Cookie;
}

void PDevice::UnregisterDebugCallback()
{
    PComPtr<ID3D12InfoQueue1> InfoQueue;
    if (DebugCallbackCookie != 0 && SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(InfoQueue.GetAddressOf()))))
    {
        InfoQueue->UnregisterMessageCallback(DebugCallbackCookie);
    }
}
