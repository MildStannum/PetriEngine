#include "RHI/Device.h"

#include "Core/Containers/Array.h"
#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "Core/Platform/PlatformDebug.h"
#include "D3D12Common.h"
#include "RHI/CommandList.h"
#include "RHI/CommandQueue.h"
#include "RHI/RHILog.h"

#include <cstdlib>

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
    if (!Features.bEnhancedBarriers)
    {
        return "no enhanced barriers";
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

// Indexed by D3D12_AUTO_BREADCRUMB_OP.
constexpr const char* BreadcrumbNames[] = {
    "SetMarker",
    "BeginEvent",
    "EndEvent",
    "DrawInstanced",
    "DrawIndexedInstanced",
    "ExecuteIndirect",
    "Dispatch",
    "CopyBufferRegion",
    "CopyTextureRegion",
    "CopyResource",
    "CopyTiles",
    "ResolveSubresource",
    "ClearRenderTargetView",
    "ClearUnorderedAccessView",
    "ClearDepthStencilView",
    "ResourceBarrier",
    "ExecuteBundle",
    "Present",
    "ResolveQueryData",
    "BeginSubmission",
    "EndSubmission",
    "DecodeFrame",
    "ProcessFrames",
    "AtomicCopyBufferUint",
    "AtomicCopyBufferUint64",
    "ResolveSubresourceRegion",
    "WriteBufferImmediate",
    "DecodeFrame1",
    "SetProtectedResourceSession",
    "DecodeFrame2",
    "ProcessFrames1",
    "BuildRaytracingAccelerationStructure",
    "EmitRaytracingAccelerationStructurePostbuildInfo",
    "CopyRaytracingAccelerationStructure",
    "DispatchRays",
    "InitializeMetaCommand",
    "ExecuteMetaCommand",
    "EstimateMotion",
    "ResolveMotionVectorHeap",
    "SetPipelineState1",
    "InitializeExtensionCommand",
    "ExecuteExtensionCommand",
    "DispatchMesh",
    "EncodeFrame",
    "ResolveEncoderOutputMetadata",
    "Barrier",
    "BeginCommandList",
    "DispatchGraph",
    "SetProgram",
};

PString GetBreadcrumbName(D3D12_AUTO_BREADCRUMB_OP Operation)
{
    if (Operation < ARRAYSIZE(BreadcrumbNames))
    {
        return BreadcrumbNames[Operation];
    }
    return PString::Format("operation {}", static_cast<int32>(Operation));
}

// DRED stores whichever form the object was named with.
PString GetDredName(const wchar_t* WideName, const char* Name)
{
    if (WideName)
    {
        return PWideString::ToUtf8(WideName);
    }
    return Name ? Name : "unnamed";
}

void LogBreadcrumbs(ID3D12DeviceRemovedExtendedData* Dred)
{
    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT Output = {};
    const HRESULT Result = Dred->GetAutoBreadcrumbsOutput(&Output);
    if (FAILED(Result))
    {
        PE_LOG(LogRHI, Error, "DRED: breadcrumbs are unavailable (0x{:08X})", static_cast<uint32>(Result));
        return;
    }

    if (!Output.pHeadAutoBreadcrumbNode)
    {
        PE_LOG(LogRHI, Error, "DRED: no breadcrumbs were recorded");
    }
    for (const D3D12_AUTO_BREADCRUMB_NODE* Node = Output.pHeadAutoBreadcrumbNode; Node; Node = Node->pNext)
    {
        const uint32 Count = Node->BreadcrumbCount;
        const uint32 Completed = Node->pLastBreadcrumbValue ? *Node->pLastBreadcrumbValue : 0;
        const PString Last = Completed > 0 && Completed <= Count
                                 ? GetBreadcrumbName(Node->pCommandHistory[Completed - 1])
                                 : "none";
        const PString Next = Completed < Count ? GetBreadcrumbName(Node->pCommandHistory[Completed]) : "none";
        PE_LOG(
            LogRHI,
            Error,
            "DRED: list '{}' on queue '{}' completed {} of {} (last: {}, next: {})",
            GetDredName(Node->pCommandListDebugNameW, Node->pCommandListDebugNameA),
            GetDredName(Node->pCommandQueueDebugNameW, Node->pCommandQueueDebugNameA),
            Completed,
            Count,
            Last,
            Next);
    }
}

void LogPageFault(ID3D12DeviceRemovedExtendedData* Dred)
{
    D3D12_DRED_PAGE_FAULT_OUTPUT Output = {};
    const HRESULT Result = Dred->GetPageFaultAllocationOutput(&Output);
    if (FAILED(Result))
    {
        PE_LOG(LogRHI, Error, "DRED: page fault data is unavailable (0x{:08X})", static_cast<uint32>(Result));
        return;
    }

    if (Output.PageFaultVA == 0)
    {
        PE_LOG(LogRHI, Error, "DRED: no page fault");
        return;
    }
    PE_LOG(LogRHI, Error, "DRED: page fault address 0x{:016X}", Output.PageFaultVA);
    for (const D3D12_DRED_ALLOCATION_NODE* Node = Output.pHeadExistingAllocationNode; Node; Node = Node->pNext)
    {
        PE_LOG(LogRHI, Error, "DRED: existing resource '{}'", GetDredName(Node->ObjectNameW, Node->ObjectNameA));
    }
    for (const D3D12_DRED_ALLOCATION_NODE* Node = Output.pHeadRecentFreedAllocationNode; Node; Node = Node->pNext)
    {
        PE_LOG(LogRHI, Error, "DRED: recently freed resource '{}'", GetDredName(Node->ObjectNameW, Node->ObjectNameA));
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
    if (Desc.bEnableDred)
    {
        EnableDred();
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

    CreateFrames();
}

PDevice::~PDevice()
{
    GraphicsQueue->WaitIdle();
    for (PFrame& Frame : Frames)
    {
        Frame.Allocator.Reset();
    }
    CommandList.Reset();
    GraphicsQueue.Reset();

    UnregisterDebugCallback();
    Device.Reset();
    Adapter.Reset();
    Factory.Reset();

    if (bDebugLayerEnabled)
    {
        LogLiveObjects();
    }
}

PCommandQueue& PDevice::GetGraphicsQueue()
{
    return *GraphicsQueue;
}

PCommandList& PDevice::BeginFrame()
{
    PE_ASSERT(!bInFrame);
    bInFrame = true;

    FrameIndex = (FrameIndex + 1) % FrameCount;
    PFrame& Frame = Frames[FrameIndex];
    GraphicsQueue->WaitForFence(Frame.FenceValue);

    PE_CHECK_HR(Frame.Allocator->Reset());
    CommandList->Reset(Frame.Allocator.Get());
    return *CommandList;
}

void PDevice::EndFrame()
{
    PE_ASSERT(bInFrame);
    bInFrame = false;

    CommandList->Close();
    Frames[FrameIndex].FenceValue = GraphicsQueue->Execute(*CommandList);
}

int32 PDevice::GetFrameIndex() const
{
    return FrameIndex;
}

void PDevice::ReportDeviceRemoved()
{
    const HRESULT Reason = Device->GetDeviceRemovedReason();
    PE_LOG(LogRHI, Error, "Device removed (0x{:08X})", static_cast<uint32>(Reason));

    PComPtr<ID3D12DeviceRemovedExtendedData> Dred;
    if (bDredEnabled && SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(Dred.GetAddressOf()))))
    {
        LogBreadcrumbs(Dred.Get());
        LogPageFault(Dred.Get());
    }

    PE_LOG(LogRHI, Fatal, "The GPU device was removed");
    // Unreachable, but the compiler does not know that Fatal exits.
    std::abort();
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

void PDevice::EnableDred()
{
    PComPtr<ID3D12DeviceRemovedExtendedDataSettings> Settings;
    const HRESULT Result = D3D12GetDebugInterface(IID_PPV_ARGS(Settings.GetAddressOf()));
    if (FAILED(Result))
    {
        PE_LOG(LogRHI, Warning, "DRED is unavailable (0x{:08X})", static_cast<uint32>(Result));
        return;
    }
    Settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    Settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    bDredEnabled = true;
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
    PE_LOG(
        LogRHI,
        Fatal,
        "No adapter supports feature level 12_0, shader model 6.6, resource binding tier 3, and enhanced barriers");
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

void PDevice::CreateFrames()
{
    GraphicsQueue = PUniquePtr<PCommandQueue>::Make(*this, "Graphics Queue");
    CommandList = PUniquePtr<PCommandList>::Make(*this, "Frame Command List");
    for (int32 Index = 0; Index < FrameCount; ++Index)
    {
        PComPtr<ID3D12CommandAllocator>& Allocator = Frames[Index].Allocator;
        PE_CHECK_HR(
            Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(Allocator.GetAddressOf())));
        Allocator->SetName(PWideString(PString::Format("Frame {} Allocator", Index)).CStr());
    }
}
