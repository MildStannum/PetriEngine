#include "RHI/Device.h"

#include "Core/Containers/Array.h"
#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "Core/Platform/PlatformDebug.h"
#include "D3D12Common.h"
#include "D3D12Convert.h"
#include "DescriptorHeap.h"
#include "RHI/CommandList.h"
#include "RHI/CommandQueue.h"
#include "RHI/RHILog.h"
#include "RootSignature.h"
#include "UploadAllocator.h"

#include <cstdlib>
#include <cstring>
#include <utility>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")

namespace
{
constexpr uint32 CubeFaceCount = 6;

constexpr D3D_FEATURE_LEVEL MinFeatureLevel = D3D_FEATURE_LEVEL_12_0;

struct PAdapterFeatures
{
    D3D_SHADER_MODEL ShaderModel = D3D_SHADER_MODEL_5_1;
    D3D12_RESOURCE_BINDING_TIER BindingTier = D3D12_RESOURCE_BINDING_TIER_1;
    bool bEnhancedBarriers = false;

    // Reads of formats such as R16G16B16A16_FLOAT through unordered access views.
    bool bTypedUavLoads = false;

    // From tier 2, one heap can hold every kind of texture.
    D3D12_RESOURCE_HEAP_TIER HeapTier = D3D12_RESOURCE_HEAP_TIER_1;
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
        Features.bTypedUavLoads = Options.TypedUAVLoadAdditionalFormats;
        Features.HeapTier = Options.ResourceHeapTier;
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

// Returns an empty string if the adapter is usable. Device is the one that was made to find out.
PString GetRejectReason(IDXGIAdapter4* Adapter, const DXGI_ADAPTER_DESC3& Desc, PComPtr<ID3D12Device>& Device)
{
    if (Desc.Flags & DXGI_ADAPTER_FLAG3_SOFTWARE)
    {
        return "software adapter";
    }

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
    if (!Features.bTypedUavLoads)
    {
        return "no typed UAV loads of additional formats";
    }
    if (Features.HeapTier < D3D12_RESOURCE_HEAP_TIER_2)
    {
        return PString::Format("resource heap tier {} is below 2", static_cast<int32>(Features.HeapTier));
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

bool IsTarget(const PTextureDesc& Desc)
{
    return PEnumFlags::HasAny(Desc.Usage, PTextureUsage::RenderTarget | PTextureUsage::DepthStencil);
}

D3D12_RESOURCE_DESC1 MakeTextureDesc(const PTextureDesc& Desc)
{
    const bool bRenderTarget = PEnumFlags::HasAny(Desc.Usage, PTextureUsage::RenderTarget);
    const bool bDepthStencil = PEnumFlags::HasAny(Desc.Usage, PTextureUsage::DepthStencil);
    PE_ASSERT(Desc.Width > 0 && Desc.Height > 0 && Desc.MipCount > 0);
    PE_ASSERT(Desc.Format != PPixelFormat::Unknown);
    PE_ASSERT(!(bRenderTarget && bDepthStencil));
    PE_ASSERT(!Desc.bCube || (Desc.Width == Desc.Height && !bRenderTarget && !bDepthStencil));
    PE_ASSERT(!Desc.bReadStoredValues || Desc.Format == PPixelFormat::R8G8B8A8UnormSrgb);

    D3D12_RESOURCE_DESC1 NativeDesc = {};
    NativeDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    NativeDesc.Width = static_cast<uint64>(Desc.Width);
    NativeDesc.Height = static_cast<uint32>(Desc.Height);
    NativeDesc.DepthOrArraySize = Desc.bCube ? CubeFaceCount : 1;
    NativeDesc.MipLevels = static_cast<uint16>(Desc.MipCount);
    NativeDesc.Format = Desc.bReadStoredValues ? DXGI_FORMAT_R8G8B8A8_TYPELESS
                                               : PD3D12Convert::ToResourceFormat(Desc.Format, Desc.Usage);
    NativeDesc.SampleDesc.Count = 1;
    if (bRenderTarget)
    {
        NativeDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    }
    if (bDepthStencil)
    {
        NativeDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        if (!PEnumFlags::HasAny(Desc.Usage, PTextureUsage::ShaderResource))
        {
            NativeDesc.Flags |= D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
        }
    }
    if (PEnumFlags::HasAny(Desc.Usage, PTextureUsage::UnorderedAccess))
    {
        NativeDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }
    return NativeDesc;
}

// Only for textures that can be cleared, see IsTarget().
D3D12_CLEAR_VALUE MakeClearValue(const PTextureDesc& Desc)
{
    D3D12_CLEAR_VALUE ClearValue = {};
    ClearValue.Format = PD3D12Convert::ToFormat(Desc.Format);
    if (PEnumFlags::HasAny(Desc.Usage, PTextureUsage::DepthStencil))
    {
        ClearValue.DepthStencil.Depth = Desc.ClearDepth;
    }
    else
    {
        ClearValue.Color[0] = Desc.ClearColor.R;
        ClearValue.Color[1] = Desc.ClearColor.G;
        ClearValue.Color[2] = Desc.ClearColor.B;
        ClearValue.Color[3] = Desc.ClearColor.A;
    }
    return ClearValue;
}

void FreeDescriptor(PDescriptorHeap& Heap, uint32 Index)
{
    if (Index != PDevice::InvalidDescriptorIndex)
    {
        Heap.Free(Index);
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
    if (Desc.bEnableGpuBasedValidation)
    {
        EnableGpuBasedValidation();
    }
    if (Desc.bEnableDred)
    {
        EnableDred();
    }

    PE_CHECK_HR(
        CreateDXGIFactory2(bDebugLayerEnabled ? DXGI_CREATE_FACTORY_DEBUG : 0, IID_PPV_ARGS(Factory.GetAddressOf())));
    SelectAdapter();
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
    PE_LOG(LogRHI, Info, "Typed UAV loads of additional formats: {}", Features.bTypedUavLoads ? "yes" : "no");
    PE_LOG(LogRHI, Info, "Resource heap tier: {}", static_cast<int32>(Features.HeapTier));

    ResourceHeap = PUniquePtr<PDescriptorHeap>::Make(
        *this, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, ResourceDescriptorCount, true, "Resource Descriptor Heap");
    RenderTargetHeap = PUniquePtr<PDescriptorHeap>::Make(
        *this, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, RenderTargetDescriptorCount, false, "Render Target Descriptor Heap");
    DepthStencilHeap = PUniquePtr<PDescriptorHeap>::Make(
        *this, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, DepthStencilDescriptorCount, false, "Depth Stencil Descriptor Heap");
    RootSignature = PRootSignature::Create(Device.Get());
    CreateFrames();
    CreateTimestampQueries();
}

PDevice::~PDevice()
{
    GraphicsQueue->WaitIdle();
    for (int32 Index = 1; Index <= FrameCount; ++Index)
    {
        // From the oldest frame, because a heap may be destroyed some frames after the textures placed in it.
        PFrame& Frame = Frames[(FrameIndex + Index) % FrameCount];
        ReleasePendingResources(Frame);
        Frame.UploadAllocator.Reset();
        Frame.TimestampBuffer.Reset();
        Frame.Allocator.Reset();
    }
    TimestampHeap.Reset();
    Textures.ForEach(
        [](const PTexture& Texture)
        {
            PE_LOG(LogRHI, Warning, "Texture '{}' was not destroyed", Texture.GetName());
        });
    Textures = PHandlePool<PTexture>();
    MemoryHeaps.ForEach(
        [](const PMemoryHeap& Heap)
        {
            PE_LOG(LogRHI, Warning, "Memory heap '{}' was not destroyed", Heap.GetName());
        });
    MemoryHeaps = PHandlePool<PMemoryHeap>();
    Buffers.ForEach(
        [](const PBuffer& Buffer)
        {
            PE_LOG(LogRHI, Warning, "Buffer '{}' was not destroyed", Buffer.GetName());
        });
    Buffers = PHandlePool<PBuffer>();
    Pipelines.ForEach(
        [](const PGraphicsPipeline& Pipeline)
        {
            PE_LOG(LogRHI, Warning, "Pipeline '{}' was not destroyed", Pipeline.GetName());
        });
    Pipelines = PHandlePool<PGraphicsPipeline>();
    ComputePipelines.ForEach(
        [](const PComputePipeline& Pipeline)
        {
            PE_LOG(LogRHI, Warning, "Pipeline '{}' was not destroyed", Pipeline.GetName());
        });
    ComputePipelines = PHandlePool<PComputePipeline>();
    RootSignature.Reset();
    DepthStencilHeap.Reset();
    RenderTargetHeap.Reset();
    ResourceHeap.Reset();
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

    ++FrameNumber;
    FrameIndex = (FrameIndex + 1) % FrameCount;
    PFrame& Frame = Frames[FrameIndex];
    GraphicsQueue->WaitForFence(Frame.FenceValue);
    ReleasePendingResources(Frame);
    Frame.UploadAllocator->Reset();
    ReadTimestamps(Frame);

    PE_CHECK_HR(Frame.Allocator->Reset());
    CommandList->Reset(Frame.Allocator.Get());
    CommandList->ResetBindings();
    return *CommandList;
}

void PDevice::EndFrame()
{
    PE_ASSERT(bInFrame);
    bInFrame = false;

    PFrame& Frame = Frames[FrameIndex];
    if (Frame.TimestampCount > 0)
    {
        CommandList->GetNative()->ResolveQueryData(
            TimestampHeap.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP,
            0,
            static_cast<uint32>(Frame.TimestampCount),
            Frame.TimestampBuffer.Get(),
            0);
    }
    CommandList->Close();
    Frame.FenceValue = GraphicsQueue->Execute(*CommandList);
}

bool PDevice::IsInFrame() const
{
    return bInFrame;
}

int32 PDevice::GetFrameIndex() const
{
    return FrameIndex;
}

int32 PDevice::GetTimestampCount() const
{
    return Timestamps.Num();
}

double PDevice::GetTimestampSeconds(int32 Index) const
{
    return static_cast<double>(Timestamps[Index]) / static_cast<double>(TimestampFrequency);
}

PTextureHandle PDevice::CreateTexture(const PTextureDesc& Desc, PStringView Name)
{
    PE_ASSERT(!Name.IsEmpty());
    const D3D12_RESOURCE_DESC1 NativeDesc = MakeTextureDesc(Desc);
    const D3D12_CLEAR_VALUE ClearValue = MakeClearValue(Desc);

    D3D12_HEAP_PROPERTIES HeapProperties = {};
    HeapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
    PComPtr<ID3D12Resource> Resource;
    PE_CHECK_HR(Device->CreateCommittedResource3(
        &HeapProperties,
        D3D12_HEAP_FLAG_NONE,
        &NativeDesc,
        PD3D12Convert::ToBarrierState(PTextureState::Common).Layout,
        IsTarget(Desc) ? &ClearValue : nullptr,
        nullptr,
        0,
        nullptr,
        IID_PPV_ARGS(Resource.GetAddressOf())));
    return AddTexture(std::move(Resource), Desc, Name);
}

void PDevice::DestroyTexture(PTextureHandle Handle)
{
    Frames[FrameIndex].PendingTextures.Add(std::move(Textures.Get(Handle)));
    Textures.Remove(Handle);
}

void PDevice::RenameTexture(PTextureHandle Handle, PStringView Name)
{
    PE_ASSERT(!Name.IsEmpty());
    PTexture& Texture = Textures.Get(Handle);
    if (Texture.Name != Name)
    {
        Texture.Name = PString(Name);
        Texture.Resource->SetName(PWideString(Name).CStr());
    }
}

PTexture& PDevice::GetTexture(PTextureHandle Handle)
{
    return Textures.Get(Handle);
}

PMemoryHeapHandle PDevice::CreateMemoryHeap(uint64 Size, PStringView Name)
{
    PE_ASSERT(Size > 0);
    PE_ASSERT(!Name.IsEmpty());

    D3D12_HEAP_DESC HeapDesc = {};
    HeapDesc.SizeInBytes = (Size + HeapAlignment - 1) / HeapAlignment * HeapAlignment;
    HeapDesc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    HeapDesc.Flags = D3D12_HEAP_FLAG_ALLOW_ALL_BUFFERS_AND_TEXTURES | D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
    PComPtr<ID3D12Heap> Heap;
    PE_CHECK_HR(Device->CreateHeap(&HeapDesc, IID_PPV_ARGS(Heap.GetAddressOf())));
    Heap->SetName(PWideString(Name).CStr());
    return MemoryHeaps.Add(PMemoryHeap(std::move(Heap), HeapDesc.SizeInBytes, Name));
}

void PDevice::DestroyMemoryHeap(PMemoryHeapHandle Handle)
{
    Frames[FrameIndex].PendingMemoryHeaps.Add(std::move(MemoryHeaps.Get(Handle)));
    MemoryHeaps.Remove(Handle);
}

const PMemoryHeap& PDevice::GetMemoryHeap(PMemoryHeapHandle Handle) const
{
    return MemoryHeaps.Get(Handle);
}

PTextureMemory PDevice::GetTextureMemory(const PTextureDesc& Desc) const
{
    const D3D12_RESOURCE_DESC1 NativeDesc = MakeTextureDesc(Desc);
    const D3D12_RESOURCE_ALLOCATION_INFO Info = Device->GetResourceAllocationInfo2(0, 1, &NativeDesc, nullptr);
    return {Info.SizeInBytes, Info.Alignment};
}

PTextureHandle
PDevice::CreatePlacedTexture(const PTextureDesc& Desc, PMemoryHeapHandle Heap, uint64 Offset, PStringView Name)
{
    PE_ASSERT(!Name.IsEmpty());
    const PMemoryHeap& Memory = GetMemoryHeap(Heap);
    const PTextureMemory Needed = GetTextureMemory(Desc);
    PE_ASSERT(Offset % Needed.Alignment == 0);
    PE_ASSERT(Needed.Size <= Memory.GetSize() && Offset <= Memory.GetSize() - Needed.Size);

    const D3D12_RESOURCE_DESC1 NativeDesc = MakeTextureDesc(Desc);
    const D3D12_CLEAR_VALUE ClearValue = MakeClearValue(Desc);
    PComPtr<ID3D12Resource> Resource;
    PE_CHECK_HR(Device->CreatePlacedResource2(
        Memory.GetNative(),
        Offset,
        &NativeDesc,
        PD3D12Convert::ToBarrierState(PTextureState::Common).Layout,
        IsTarget(Desc) ? &ClearValue : nullptr,
        0,
        nullptr,
        IID_PPV_ARGS(Resource.GetAddressOf())));
    const PTextureHandle Handle = AddTexture(std::move(Resource), Desc, Name);
    Textures.Get(Handle).State = PTextureState::Inactive;
    return Handle;
}

PTexture* PDevice::FindTexture(PTextureHandle Handle)
{
    return Textures.Find(Handle);
}

PBufferHandle PDevice::CreateBuffer(const PBufferDesc& Desc, PStringView Name)
{
    PE_ASSERT(Desc.Size > 0 && Desc.Size % (Desc.Stride > 0 ? Desc.Stride : sizeof(uint32)) == 0);
    PE_ASSERT(!(Desc.bCpuWritable && PEnumFlags::HasAny(Desc.Usage, PBufferUsage::UnorderedAccess)));
    PE_ASSERT(
        !PEnumFlags::HasAny(Desc.Usage, PBufferUsage::ConstantBuffer) || Desc.Size % ConstantBufferAlignment == 0);
    PE_ASSERT(!Name.IsEmpty());
    return Buffers.Add(MakeBuffer(Desc, Name));
}

void PDevice::DestroyBuffer(PBufferHandle Handle)
{
    Frames[FrameIndex].PendingBuffers.Add(std::move(Buffers.Get(Handle)));
    Buffers.Remove(Handle);
}

PBuffer& PDevice::GetBuffer(PBufferHandle Handle)
{
    return Buffers.Get(Handle);
}

PBuffer* PDevice::FindBuffer(PBufferHandle Handle)
{
    return Buffers.Find(Handle);
}

PResult<PPipelineHandle> PDevice::CreateGraphicsPipeline(const PGraphicsPipelineDesc& Desc, PStringView Name)
{
    PResult<PGraphicsPipeline> Pipeline = MakeGraphicsPipeline(Desc, Name);
    if (!Pipeline.IsOk())
    {
        return PError{Pipeline.GetError()};
    }
    return AddGraphicsPipeline(std::move(Pipeline.GetValue()));
}

PResult<PGraphicsPipeline> PDevice::MakeGraphicsPipeline(const PGraphicsPipelineDesc& Desc, PStringView Name) const
{
    const int32 ColorCount = Desc.GetColorCount();
    PE_ASSERT(Desc.VertexShader.Data);
    PE_ASSERT(Desc.PixelShader.Data || ColorCount == 0);
    PE_ASSERT(ColorCount > 0 || Desc.DepthFormat != PPixelFormat::Unknown);
    PE_ASSERT(!Name.IsEmpty());

    D3D12_GRAPHICS_PIPELINE_STATE_DESC NativeDesc = {};
    NativeDesc.pRootSignature = RootSignature.Get();
    NativeDesc.VS = {Desc.VertexShader.Data, Desc.VertexShader.Size};
    NativeDesc.PS = {Desc.PixelShader.Data, Desc.PixelShader.Size};

    D3D12_INPUT_ELEMENT_DESC InputElements[PVertexLayout::MaxElements] = {};
    for (int32 Index = 0; Index < Desc.VertexLayout.ElementCount; ++Index)
    {
        const PVertexElement& Element = Desc.VertexLayout.Elements[Index];
        InputElements[Index].SemanticName = Element.Semantic.ToString().CStr();
        InputElements[Index].SemanticIndex = Element.SemanticIndex;
        InputElements[Index].Format = PD3D12Convert::ToFormat(Element.Format);
        InputElements[Index].InputSlot = Element.Stream;
        InputElements[Index].AlignedByteOffset = Element.Offset;
        InputElements[Index].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
    }
    NativeDesc.InputLayout = {InputElements, static_cast<uint32>(Desc.VertexLayout.ElementCount)};

    D3D12_RENDER_TARGET_BLEND_DESC& Blend = NativeDesc.BlendState.RenderTarget[0];
    Blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    if (Desc.Blend.bEnabled)
    {
        Blend.BlendEnable = TRUE;
        Blend.SrcBlend = PD3D12Convert::ToBlend(Desc.Blend.SourceColor);
        Blend.DestBlend = PD3D12Convert::ToBlend(Desc.Blend.DestColor);
        Blend.BlendOp = D3D12_BLEND_OP_ADD;
        Blend.SrcBlendAlpha = PD3D12Convert::ToBlend(Desc.Blend.SourceAlpha);
        Blend.DestBlendAlpha = PD3D12Convert::ToBlend(Desc.Blend.DestAlpha);
        Blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    }
    NativeDesc.SampleMask = UINT_MAX;
    NativeDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    NativeDesc.RasterizerState.CullMode = PD3D12Convert::ToCullMode(Desc.CullMode);
    NativeDesc.RasterizerState.DepthBias = Desc.DepthBias;
    NativeDesc.RasterizerState.SlopeScaledDepthBias = Desc.SlopeScaledDepthBias;
    NativeDesc.RasterizerState.DepthClipEnable = Desc.bDepthClip;
    NativeDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    NativeDesc.NumRenderTargets = static_cast<uint32>(ColorCount);
    for (int32 Index = 0; Index < ColorCount; ++Index)
    {
        NativeDesc.RTVFormats[Index] = PD3D12Convert::ToFormat(Desc.ColorFormats[Index]);
    }
    NativeDesc.SampleDesc.Count = 1;
    if (Desc.DepthFormat != PPixelFormat::Unknown)
    {
        // Disabling the depth test in D3D12 also disables writes, so a write without a test always passes instead.
        NativeDesc.DepthStencilState.DepthEnable = Desc.bDepthTest || Desc.bDepthWrite;
        NativeDesc.DepthStencilState.DepthWriteMask = Desc.bDepthWrite ? D3D12_DEPTH_WRITE_MASK_ALL
                                                                       : D3D12_DEPTH_WRITE_MASK_ZERO;
        NativeDesc.DepthStencilState.DepthFunc = Desc.bDepthTest
                                                     ? PD3D12Convert::ToComparisonFunction(Desc.DepthCompare)
                                                     : D3D12_COMPARISON_FUNC_ALWAYS;
        NativeDesc.DSVFormat = PD3D12Convert::ToFormat(Desc.DepthFormat);
    }

    PComPtr<ID3D12PipelineState> State;
    const PResult<void> Result = CheckPipelineResult(
        Device->CreateGraphicsPipelineState(&NativeDesc, IID_PPV_ARGS(State.GetAddressOf())), Name);
    if (!Result.IsOk())
    {
        return PError{Result.GetError()};
    }
    State->SetName(PWideString(Name).CStr());
    return PGraphicsPipeline(std::move(State), Name);
}

PPipelineHandle PDevice::AddGraphicsPipeline(PGraphicsPipeline Pipeline)
{
    return Pipelines.Add(std::move(Pipeline));
}

void PDevice::DestroyGraphicsPipeline(PPipelineHandle Handle)
{
    Frames[FrameIndex].PendingPipelines.Add(std::move(Pipelines.Get(Handle)));
    Pipelines.Remove(Handle);
}

PGraphicsPipeline& PDevice::GetGraphicsPipeline(PPipelineHandle Handle)
{
    return Pipelines.Get(Handle);
}

PResult<PComputePipelineHandle> PDevice::CreateComputePipeline(const PComputePipelineDesc& Desc, PStringView Name)
{
    PResult<PComputePipeline> Pipeline = MakeComputePipeline(Desc, Name);
    if (!Pipeline.IsOk())
    {
        return PError{Pipeline.GetError()};
    }
    return AddComputePipeline(std::move(Pipeline.GetValue()));
}

PResult<PComputePipeline> PDevice::MakeComputePipeline(const PComputePipelineDesc& Desc, PStringView Name) const
{
    PE_ASSERT(Desc.ComputeShader.Data);
    PE_ASSERT(!Name.IsEmpty());

    D3D12_COMPUTE_PIPELINE_STATE_DESC NativeDesc = {};
    NativeDesc.pRootSignature = RootSignature.Get();
    NativeDesc.CS = {Desc.ComputeShader.Data, Desc.ComputeShader.Size};

    PComPtr<ID3D12PipelineState> State;
    const PResult<void> Result = CheckPipelineResult(
        Device->CreateComputePipelineState(&NativeDesc, IID_PPV_ARGS(State.GetAddressOf())), Name);
    if (!Result.IsOk())
    {
        return PError{Result.GetError()};
    }
    State->SetName(PWideString(Name).CStr());
    return PComputePipeline(std::move(State), Name);
}

PComputePipelineHandle PDevice::AddComputePipeline(PComputePipeline Pipeline)
{
    return ComputePipelines.Add(std::move(Pipeline));
}

void PDevice::DestroyComputePipeline(PComputePipelineHandle Handle)
{
    Frames[FrameIndex].PendingComputePipelines.Add(std::move(ComputePipelines.Get(Handle)));
    ComputePipelines.Remove(Handle);
}

PComputePipeline& PDevice::GetComputePipeline(PComputePipelineHandle Handle)
{
    return ComputePipelines.Get(Handle);
}

PUploadAllocation PDevice::AllocateUpload(uint64 Size, uint64 Alignment)
{
    PE_ASSERT(bInFrame);
    PE_ASSERT(Size > 0);
    PE_ASSERT(Alignment > 0 && (Alignment & (Alignment - 1)) == 0);

    PFrame& Frame = Frames[FrameIndex];
    if (Size <= UploadPageSize)
    {
        return Frame.UploadAllocator->Allocate(Size, Alignment);
    }

    // Already pending, so it is released once the GPU finishes this frame.
    PBufferDesc Desc;
    Desc.Size = Size;
    Desc.bCpuWritable = true;
    Frame.PendingBuffers.Add(MakeBuffer(Desc, "Large Upload"));
    const PBuffer& Buffer = Frame.PendingBuffers.Last();
    return {Buffer.GetMappedData(), Buffer.GetGpuAddress(), Buffer.GetNative(), 0};
}

ID3D12DescriptorHeap* PDevice::GetResourceDescriptorHeap() const
{
    return ResourceHeap->GetNative();
}

uint32 PDevice::AllocateResourceDescriptor()
{
    return ResourceHeap->Allocate();
}

void PDevice::FreeResourceDescriptor(uint32 Index)
{
    ResourceHeap->Free(Index);
}

D3D12_CPU_DESCRIPTOR_HANDLE PDevice::GetResourceDescriptorCpuHandle(uint32 Index) const
{
    return ResourceHeap->GetCpuHandle(Index);
}

D3D12_GPU_DESCRIPTOR_HANDLE PDevice::GetResourceDescriptorGpuHandle(uint32 Index) const
{
    return ResourceHeap->GetGpuHandle(Index);
}

void PDevice::ReportDeviceRemoved() const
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

uint64 PDevice::GetUsedVideoMemory() const
{
    DXGI_QUERY_VIDEO_MEMORY_INFO Info = {};
    PE_CHECK_HR(Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info));
    return Info.CurrentUsage;
}

bool PDevice::IsDebugLayerEnabled() const
{
    return bDebugLayerEnabled;
}

bool PDevice::IsGpuBasedValidationEnabled() const
{
    return bGpuBasedValidationEnabled;
}

bool PDevice::SupportsEnhancedBarriers() const
{
    return bEnhancedBarriers;
}

bool PDevice::SupportsUnorderedAccess(PPixelFormat Format, bool bRead) const
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT Support = {};
    Support.Format = PD3D12Convert::ToFormat(Format);
    if (FAILED(Device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &Support, sizeof(Support))))
    {
        return false;
    }
    return (Support.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW) &&
           (Support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) &&
           (!bRead || (Support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD));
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

void PDevice::EnableGpuBasedValidation()
{
    if (!bDebugLayerEnabled)
    {
        PE_LOG(LogRHI, Warning, "GPU-based validation needs the debug layer");
        return;
    }

    PComPtr<ID3D12Debug1> Debug;
    const HRESULT Result = D3D12GetDebugInterface(IID_PPV_ARGS(Debug.GetAddressOf()));
    if (FAILED(Result))
    {
        PE_LOG(LogRHI, Warning, "GPU-based validation is unavailable (0x{:08X})", static_cast<uint32>(Result));
        return;
    }
    Debug->SetEnableGPUBasedValidation(TRUE);
    bGpuBasedValidationEnabled = true;
    PE_LOG(LogRHI, Info, "GPU-based validation: on");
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
        PComPtr<ID3D12Device> Created;
        const PString Reason = GetRejectReason(Candidate.Get(), Desc, Created);
        if (Reason.IsEmpty())
        {
            // Another D3D12CreateDevice() would take a second.
            const HRESULT DeviceResult = Created->QueryInterface(IID_PPV_ARGS(Device.GetAddressOf()));
            if (FAILED(DeviceResult))
            {
                PE_LOG(
                    LogRHI,
                    Fatal,
                    "Failed to create ID3D12Device10 (0x{:08X}). Windows 11 22H2 or later is required.",
                    static_cast<uint32>(DeviceResult));
            }
            Adapter = std::move(Candidate);
            return;
        }
        PE_LOG(LogRHI, Info, "Skipped adapter {}: {}", PWideString::ToUtf8(Desc.Description), Reason);
    }
    PE_LOG(LogRHI, Fatal, "No adapter meets the requirements. The log above has the reason for each one.");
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
        Frames[Index].UploadAllocator = PUniquePtr<PUploadAllocator>::Make(*this);
    }
}

void PDevice::CreateTimestampQueries()
{
    PE_CHECK_HR(GraphicsQueue->GetNative()->GetTimestampFrequency(&TimestampFrequency));

    D3D12_QUERY_HEAP_DESC HeapDesc = {};
    HeapDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    HeapDesc.Count = MaxTimestampCount;
    PE_CHECK_HR(Device->CreateQueryHeap(&HeapDesc, IID_PPV_ARGS(TimestampHeap.GetAddressOf())));
    TimestampHeap->SetName(L"Timestamp Query Heap");

    D3D12_HEAP_PROPERTIES HeapProperties = {};
    HeapProperties.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC1 BufferDesc = {};
    BufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    BufferDesc.Width = MaxTimestampCount * sizeof(uint64);
    BufferDesc.Height = 1;
    BufferDesc.DepthOrArraySize = 1;
    BufferDesc.MipLevels = 1;
    BufferDesc.SampleDesc.Count = 1;
    BufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    for (int32 Index = 0; Index < FrameCount; ++Index)
    {
        PComPtr<ID3D12Resource>& Buffer = Frames[Index].TimestampBuffer;
        PE_CHECK_HR(Device->CreateCommittedResource3(
            &HeapProperties,
            D3D12_HEAP_FLAG_NONE,
            &BufferDesc,
            D3D12_BARRIER_LAYOUT_UNDEFINED,
            nullptr,
            nullptr,
            0,
            nullptr,
            IID_PPV_ARGS(Buffer.GetAddressOf())));
        Buffer->SetName(PWideString(PString::Format("Frame {} Timestamps", Index)).CStr());
    }
}

void PDevice::ReadTimestamps(PFrame& Frame)
{
    Timestamps.SetNum(Frame.TimestampCount);
    if (Frame.TimestampCount == 0)
    {
        return;
    }

    const uint64 Size = static_cast<uint64>(Frame.TimestampCount) * sizeof(uint64);
    const D3D12_RANGE ReadRange = {0, Size};
    const D3D12_RANGE WrittenRange = {0, 0};
    void* Data = nullptr;
    PE_CHECK_HR(Frame.TimestampBuffer->Map(0, &ReadRange, &Data));
    std::memcpy(Timestamps.GetData(), Data, Size);
    Frame.TimestampBuffer->Unmap(0, &WrittenRange);
    Frame.TimestampCount = 0;
}

PTextureHandle PDevice::AddTexture(PComPtr<ID3D12Resource> Resource, const PTextureDesc& Desc, PStringView Name)
{
    PTexture Texture(std::move(Resource), Desc, Name);
    ID3D12Resource* const Native = Texture.GetNative();
    Native->SetName(PWideString(Name).CStr());

    if (PEnumFlags::HasAny(Desc.Usage, PTextureUsage::ShaderResource))
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC ViewDesc = {};
        ViewDesc.Format = PD3D12Convert::ToShaderResourceFormat(Desc.Format);
        ViewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (Desc.bReadStoredValues)
        {
            ViewDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        }
        if (Desc.bReadStoredValues || Desc.bIgnoreAlpha)
        {
            ViewDesc.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
                D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_1,
                D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_2,
                D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
        }
        if (Desc.bCube)
        {
            ViewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            ViewDesc.TextureCube.MipLevels = static_cast<uint32>(Desc.MipCount);
        }
        else
        {
            ViewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            ViewDesc.Texture2D.MipLevels = static_cast<uint32>(Desc.MipCount);
        }
        Texture.ShaderResourceIndex = ResourceHeap->Allocate();
        Device->CreateShaderResourceView(Native, &ViewDesc, ResourceHeap->GetCpuHandle(Texture.ShaderResourceIndex));
    }
    if (PEnumFlags::HasAny(Desc.Usage, PTextureUsage::UnorderedAccess))
    {
        for (int32 Mip = 0; Mip < Desc.MipCount; ++Mip)
        {
            D3D12_UNORDERED_ACCESS_VIEW_DESC ViewDesc = {};
            ViewDesc.Format = PD3D12Convert::ToFormat(Desc.Format);
            if (Desc.bCube)
            {
                ViewDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
                ViewDesc.Texture2DArray.MipSlice = static_cast<uint32>(Mip);
                ViewDesc.Texture2DArray.ArraySize = CubeFaceCount;
            }
            else
            {
                ViewDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                ViewDesc.Texture2D.MipSlice = static_cast<uint32>(Mip);
            }
            const uint32 Index = ResourceHeap->Allocate();
            Device->CreateUnorderedAccessView(Native, nullptr, &ViewDesc, ResourceHeap->GetCpuHandle(Index));
            Texture.UnorderedAccessIndices.Add(Index);
        }
    }
    if (PEnumFlags::HasAny(Desc.Usage, PTextureUsage::RenderTarget))
    {
        D3D12_RENDER_TARGET_VIEW_DESC ViewDesc = {};
        ViewDesc.Format = PD3D12Convert::ToFormat(Desc.Format);
        ViewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        Texture.RenderTargetIndex = RenderTargetHeap->Allocate();
        Device->CreateRenderTargetView(Native, &ViewDesc, RenderTargetHeap->GetCpuHandle(Texture.RenderTargetIndex));
    }
    if (PEnumFlags::HasAny(Desc.Usage, PTextureUsage::DepthStencil))
    {
        D3D12_DEPTH_STENCIL_VIEW_DESC ViewDesc = {};
        ViewDesc.Format = PD3D12Convert::ToFormat(Desc.Format);
        ViewDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        Texture.DepthStencilIndex = DepthStencilHeap->Allocate();
        Device->CreateDepthStencilView(Native, &ViewDesc, DepthStencilHeap->GetCpuHandle(Texture.DepthStencilIndex));
    }
    return Textures.Add(std::move(Texture));
}

void PDevice::AddRawRenderTargetView(PTextureHandle Handle, PPixelFormat Format)
{
    PTexture& Texture = Textures.Get(Handle);
    PE_ASSERT(Texture.RawRenderTargetIndex == InvalidDescriptorIndex);

    D3D12_RENDER_TARGET_VIEW_DESC ViewDesc = {};
    ViewDesc.Format = PD3D12Convert::ToFormat(Format);
    ViewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    Texture.RawRenderTargetIndex = RenderTargetHeap->Allocate();
    Device->CreateRenderTargetView(
        Texture.GetNative(), &ViewDesc, RenderTargetHeap->GetCpuHandle(Texture.RawRenderTargetIndex));
}

void PDevice::DestroyTextureNow(PTextureHandle Handle)
{
    FreeDescriptors(Textures.Get(Handle));
    Textures.Remove(Handle);
}

void PDevice::FreeDescriptors(const PTexture& Texture)
{
    FreeDescriptor(*ResourceHeap, Texture.ShaderResourceIndex);
    for (const uint32 Index : Texture.UnorderedAccessIndices)
    {
        FreeDescriptor(*ResourceHeap, Index);
    }
    FreeDescriptor(*RenderTargetHeap, Texture.RenderTargetIndex);
    FreeDescriptor(*RenderTargetHeap, Texture.RawRenderTargetIndex);
    FreeDescriptor(*DepthStencilHeap, Texture.DepthStencilIndex);
}

void PDevice::FreeDescriptors(const PBuffer& Buffer)
{
    FreeDescriptor(*ResourceHeap, Buffer.ShaderResourceIndex);
    FreeDescriptor(*ResourceHeap, Buffer.UnorderedAccessIndex);
    FreeDescriptor(*ResourceHeap, Buffer.ConstantBufferIndex);
}

PResult<void> PDevice::CheckPipelineResult(long Result, PStringView Name) const
{
    if (SUCCEEDED(Result))
    {
        return {};
    }
    if (FAILED(Device->GetDeviceRemovedReason()))
    {
        ReportDeviceRemoved();
    }
    PError Error{PString::Format("Failed to create pipeline '{}': {}", Name, PHResult::ToString(Result))};
    PE_LOG(LogRHI, Error, "{}", Error.Message);
    return Error;
}

PBuffer PDevice::MakeBuffer(const PBufferDesc& Desc, PStringView Name)
{
    const bool bUnorderedAccess = PEnumFlags::HasAny(Desc.Usage, PBufferUsage::UnorderedAccess);

    D3D12_RESOURCE_DESC1 NativeDesc = {};
    NativeDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    NativeDesc.Width = Desc.Size;
    NativeDesc.Height = 1;
    NativeDesc.DepthOrArraySize = 1;
    NativeDesc.MipLevels = 1;
    NativeDesc.SampleDesc.Count = 1;
    NativeDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    NativeDesc.Flags = bUnorderedAccess ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;

    D3D12_HEAP_PROPERTIES HeapProperties = {};
    HeapProperties.Type = Desc.bCpuWritable ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_DEFAULT;
    if (Desc.bCpuReadable)
    {
        PE_ASSERT(!Desc.bCpuWritable && Desc.Usage == PBufferUsage::None);
        HeapProperties.Type = D3D12_HEAP_TYPE_READBACK;
    }
    PComPtr<ID3D12Resource> Resource;
    PE_CHECK_HR(Device->CreateCommittedResource3(
        &HeapProperties,
        D3D12_HEAP_FLAG_NONE,
        &NativeDesc,
        D3D12_BARRIER_LAYOUT_UNDEFINED,
        nullptr,
        nullptr,
        0,
        nullptr,
        IID_PPV_ARGS(Resource.GetAddressOf())));
    Resource->SetName(PWideString(Name).CStr());

    PBuffer Buffer(std::move(Resource), Desc, Name);
    const bool bStructured = Desc.Stride > 0;
    const DXGI_FORMAT ViewFormat = bStructured ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_TYPELESS;
    const uint32 ElementCount = static_cast<uint32>(Desc.Size / (bStructured ? Desc.Stride : sizeof(uint32)));
    if (PEnumFlags::HasAny(Desc.Usage, PBufferUsage::ShaderResource))
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC ViewDesc = {};
        ViewDesc.Format = ViewFormat;
        ViewDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        ViewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        ViewDesc.Buffer.NumElements = ElementCount;
        ViewDesc.Buffer.StructureByteStride = Desc.Stride;
        ViewDesc.Buffer.Flags = bStructured ? D3D12_BUFFER_SRV_FLAG_NONE : D3D12_BUFFER_SRV_FLAG_RAW;
        Buffer.ShaderResourceIndex = ResourceHeap->Allocate();
        Device->CreateShaderResourceView(
            Buffer.GetNative(), &ViewDesc, ResourceHeap->GetCpuHandle(Buffer.ShaderResourceIndex));
    }
    if (bUnorderedAccess)
    {
        D3D12_UNORDERED_ACCESS_VIEW_DESC ViewDesc = {};
        ViewDesc.Format = ViewFormat;
        ViewDesc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        ViewDesc.Buffer.NumElements = ElementCount;
        ViewDesc.Buffer.StructureByteStride = Desc.Stride;
        ViewDesc.Buffer.Flags = bStructured ? D3D12_BUFFER_UAV_FLAG_NONE : D3D12_BUFFER_UAV_FLAG_RAW;
        Buffer.UnorderedAccessIndex = ResourceHeap->Allocate();
        Device->CreateUnorderedAccessView(
            Buffer.GetNative(), nullptr, &ViewDesc, ResourceHeap->GetCpuHandle(Buffer.UnorderedAccessIndex));
    }
    if (PEnumFlags::HasAny(Desc.Usage, PBufferUsage::ConstantBuffer))
    {
        const D3D12_CONSTANT_BUFFER_VIEW_DESC ViewDesc = {Buffer.GetGpuAddress(), static_cast<uint32>(Desc.Size)};
        Buffer.ConstantBufferIndex = ResourceHeap->Allocate();
        Device->CreateConstantBufferView(&ViewDesc, ResourceHeap->GetCpuHandle(Buffer.ConstantBufferIndex));
    }
    return Buffer;
}

void PDevice::ReleasePendingResources(PFrame& Frame)
{
    for (const PTexture& Texture : Frame.PendingTextures)
    {
        FreeDescriptors(Texture);
    }
    Frame.PendingTextures.Clear();
    Frame.PendingMemoryHeaps.Clear();

    for (const PBuffer& Buffer : Frame.PendingBuffers)
    {
        FreeDescriptors(Buffer);
    }
    Frame.PendingBuffers.Clear();
    Frame.PendingPipelines.Clear();
    Frame.PendingComputePipelines.Clear();
}
