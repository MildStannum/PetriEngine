#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/HandlePool.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Result.h"
#include "RHI/Buffer.h"
#include "RHI/ComPtr.h"
#include "RHI/MemoryHeap.h"
#include "RHI/Pipeline.h"
#include "RHI/Texture.h"

#include <atomic>

class PCommandList;
class PCommandQueue;
class PDescriptorHeap;
class PUploadAllocator;
struct D3D12_CPU_DESCRIPTOR_HANDLE;
struct D3D12_GPU_DESCRIPTOR_HANDLE;
struct ID3D12CommandAllocator;
struct ID3D12DescriptorHeap;
struct ID3D12Device10;
struct ID3D12QueryHeap;
struct ID3D12RootSignature;
struct IDXGIAdapter4;
struct IDXGIFactory7;

struct PDeviceDesc
{
    bool bEnableDebugLayer = PE_BUILD_DEBUG;

    // Checks resource states and descriptors on the GPU. Much slower. Needs the debug layer.
    bool bEnableGpuBasedValidation = false;

    // Records which commands finished, for the log when the GPU device is removed.
    bool bEnableDred = true;
};

// A piece of upload memory.
struct PUploadAllocation
{
    // Write only, because reading this memory is slow.
    void* Data = nullptr;
    uint64 GpuAddress = 0;

    // The buffer that contains the piece, and the position of the piece in it. For copy commands.
    ID3D12Resource* Resource = nullptr;
    uint64 Offset = 0;
};

// What a texture needs in a heap.
struct PTextureMemory
{
    uint64 Size = 0;

    // The offset of the texture in a heap must be a multiple of it.
    uint64 Alignment = 0;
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

    // Small pages, because large mapped buffers slow down RenderDoc captures.
    static constexpr uint64 UploadPageSize = 1048576;
    static constexpr uint64 ConstantBufferAlignment = 256;
    static constexpr uint64 TextureDataAlignment = 512;
    static constexpr uint64 HeapAlignment = 65536;

    // 32-bit values that PCommandList::SetDrawConstants() can set.
    static constexpr int32 DrawConstantCount = 8;

    // For each frame.
    static constexpr int32 MaxTimestampCount = 256;

    explicit PDevice(const PDeviceDesc& Desc);
    ~PDevice();

    PDevice(const PDevice&) = delete;
    PDevice& operator=(const PDevice&) = delete;

    PCommandQueue& GetGraphicsQueue();

    // Waits until the GPU finishes the frame recorded FrameCount frames ago, then opens the command list.
    PCommandList& BeginFrame();
    void EndFrame();

    // Between BeginFrame() and EndFrame().
    bool IsInFrame() const;

    // From 0 to FrameCount - 1.
    int32 GetFrameIndex() const;

    // Of the frame recorded FrameCount frames ago. Call them between BeginFrame() and EndFrame().
    int32 GetTimestampCount() const;

    // Index is what PCommandList::WriteTimestamp() returned in that frame. Only the difference of two has a meaning.
    double GetTimestampSeconds(int32 Index) const;

    // Create and destroy resources only on the thread that runs the frames.
    PTextureHandle CreateTexture(const PTextureDesc& Desc, PStringView Name);

    // The handle becomes invalid at once. The memory is released when the GPU finishes the current frame.
    void DestroyTexture(PTextureHandle Handle);

    // Changes the name graphics debuggers show.
    void RenameTexture(PTextureHandle Handle, PStringView Name);

    // The result is valid until the next texture is created.
    PTexture& GetTexture(PTextureHandle Handle);

    // Size is rounded up to a multiple of HeapAlignment.
    PMemoryHeapHandle CreateMemoryHeap(uint64 Size, PStringView Name);

    // Destroy the textures placed in the heap first. The handle becomes invalid at once.
    // The memory is released when the GPU finishes the current frame.
    void DestroyMemoryHeap(PMemoryHeapHandle Handle);
    const PMemoryHeap& GetMemoryHeap(PMemoryHeapHandle Handle) const;

    // What a texture with the description needs in a heap.
    PTextureMemory GetTextureMemory(const PTextureDesc& Desc) const;

    // The texture uses the memory of the heap from Offset, and may share it with other textures.
    // Only one of them holds content at a time. It starts in the Inactive state, see PCommandList::ActivateTexture().
    PTextureHandle
    CreatePlacedTexture(const PTextureDesc& Desc, PMemoryHeapHandle Heap, uint64 Offset, PStringView Name);

    // Returns nullptr if the texture was destroyed.
    PTexture* FindTexture(PTextureHandle Handle);

    // These follow the same rules as the texture functions.
    PBufferHandle CreateBuffer(const PBufferDesc& Desc, PStringView Name);
    void DestroyBuffer(PBufferHandle Handle);
    PBuffer& GetBuffer(PBufferHandle Handle);
    PBuffer* FindBuffer(PBufferHandle Handle);

    // These follow the same rules as the texture functions.
    // Fails if the shaders do not match each other or the root signature. The debug layer logs the reason.
    PResult<PPipelineHandle> CreateGraphicsPipeline(const PGraphicsPipelineDesc& Desc, PStringView Name);

    // The two halves of CreateGraphicsPipeline(). Only the first one is thread-safe, and it takes nearly all the time.
    PResult<PGraphicsPipeline> MakeGraphicsPipeline(const PGraphicsPipelineDesc& Desc, PStringView Name) const;
    PPipelineHandle AddGraphicsPipeline(PGraphicsPipeline Pipeline);
    void DestroyGraphicsPipeline(PPipelineHandle Handle);
    PGraphicsPipeline& GetGraphicsPipeline(PPipelineHandle Handle);

    // These follow the same rules as the graphics pipeline functions.
    PResult<PComputePipelineHandle> CreateComputePipeline(const PComputePipelineDesc& Desc, PStringView Name);
    PResult<PComputePipeline> MakeComputePipeline(const PComputePipelineDesc& Desc, PStringView Name) const;
    PComputePipelineHandle AddComputePipeline(PComputePipeline Pipeline);
    void DestroyComputePipeline(PComputePipelineHandle Handle);
    PComputePipeline& GetComputePipeline(PComputePipelineHandle Handle);

    // Call it between BeginFrame() and EndFrame(). Only commands of the same frame may use the result.
    // Alignment is a power of two.
    PUploadAllocation AllocateUpload(uint64 Size, uint64 Alignment);

    // The only heap that shaders can see.
    ID3D12DescriptorHeap* GetResourceDescriptorHeap() const;

    // A slot in the resource descriptor heap for a view that the RHI does not create.
    uint32 AllocateResourceDescriptor();

    // The GPU must have finished every command that uses the slot.
    void FreeResourceDescriptor(uint32 Index);
    D3D12_CPU_DESCRIPTOR_HANDLE GetResourceDescriptorCpuHandle(uint32 Index) const;
    D3D12_GPU_DESCRIPTOR_HANDLE GetResourceDescriptorGpuHandle(uint32 Index) const;

    // Logs the reason and the DRED records, then terminates the process.
    [[noreturn]] void ReportDeviceRemoved() const;

    ID3D12Device10* GetNative() const;
    IDXGIFactory7* GetFactory() const;
    IDXGIAdapter4* GetAdapter() const;

    const PString& GetAdapterName() const;

    // The memory of the GPU that this process uses now, in bytes.
    uint64 GetUsedVideoMemory() const;
    bool IsDebugLayerEnabled() const;
    bool IsGpuBasedValidationEnabled() const;
    bool SupportsEnhancedBarriers() const;

    // Whether shaders can write to a texture of the format through an unordered access view, and with bRead also read
    // it.
    bool SupportsUnorderedAccess(PPixelFormat Format, bool bRead) const;

    // Warnings and errors reported by the debug layer.
    int32 GetDebugMessageCount() const;

private:
    friend class PCommandList;
    friend class PSwapChain;
    friend class PUploadAllocator;

    struct PFrame
    {
        PComPtr<ID3D12CommandAllocator> Allocator;
        uint64 FenceValue = 0;

        PUniquePtr<PUploadAllocator> UploadAllocator;

        // The CPU reads the timestamps from here after the GPU finishes the frame.
        PComPtr<ID3D12Resource> TimestampBuffer;
        int32 TimestampCount = 0;

        // Destroyed resources that the GPU may still use.
        PArray<PTexture> PendingTextures;
        PArray<PMemoryHeap> PendingMemoryHeaps;
        PArray<PBuffer> PendingBuffers;
        PArray<PGraphicsPipeline> PendingPipelines;
        PArray<PComputePipeline> PendingComputePipelines;
    };

    void EnableDebugLayer();
    void EnableGpuBasedValidation();
    void EnableDred();

    // Creates the device too.
    void SelectAdapter();
    void RegisterDebugCallback();
    void UnregisterDebugCallback();
    void CreateFrames();
    void CreateTimestampQueries();

    // Copies the results of the frame to Timestamps. The GPU must have finished the frame.
    void ReadTimestamps(PFrame& Frame);

    // Creates the views for an existing resource and adds it to the pool.
    PTextureHandle AddTexture(PComPtr<ID3D12Resource> Resource, const PTextureDesc& Desc, PStringView Name);

    // Creates the view for PCommandList::SetRawRenderTarget().
    void AddRawRenderTargetView(PTextureHandle Handle, PPixelFormat Format);

    // For textures the GPU no longer uses.
    void DestroyTextureNow(PTextureHandle Handle);
    void FreeDescriptors(const PTexture& Texture);
    void FreeDescriptors(const PBuffer& Buffer);

    // Logs the reason if the pipeline could not be created. Does not return if the GPU device is removed.
    PResult<void> CheckPipelineResult(long Result, PStringView Name) const;

    // Creates the buffer and its views without adding it to the pool.
    PBuffer MakeBuffer(const PBufferDesc& Desc, PStringView Name);

    void ReleasePendingResources(PFrame& Frame);

    PComPtr<IDXGIFactory7> Factory;
    PComPtr<IDXGIAdapter4> Adapter;
    PComPtr<ID3D12Device10> Device;
    PUniquePtr<PCommandQueue> GraphicsQueue;
    PUniquePtr<PCommandList> CommandList;
    PUniquePtr<PDescriptorHeap> ResourceHeap;
    PUniquePtr<PDescriptorHeap> RenderTargetHeap;
    PUniquePtr<PDescriptorHeap> DepthStencilHeap;
    PComPtr<ID3D12RootSignature> RootSignature;
    PHandlePool<PMemoryHeap> MemoryHeaps;
    PHandlePool<PTexture> Textures;
    PHandlePool<PBuffer> Buffers;
    PHandlePool<PGraphicsPipeline> Pipelines;
    PHandlePool<PComputePipeline> ComputePipelines;
    PFrame Frames[FrameCount];

    // One is enough, because each frame copies its results out before the next one starts on the GPU.
    PComPtr<ID3D12QueryHeap> TimestampHeap;
    uint64 TimestampFrequency = 1;

    // In ticks. See GetTimestampCount().
    PArray<uint64> Timestamps;
    int32 FrameIndex = 0;

    // Counts BeginFrame() calls.
    uint64 FrameNumber = 0;
    PString AdapterName;
    std::atomic<int32> DebugMessageCount = 0;
    uint32 DebugCallbackCookie = 0;
    bool bDebugLayerEnabled = false;
    bool bGpuBasedValidationEnabled = false;
    bool bDredEnabled = false;
    bool bEnhancedBarriers = false;
    bool bInFrame = false;
};
