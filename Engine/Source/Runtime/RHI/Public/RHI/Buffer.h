#pragma once

#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/EnumFlags.h"
#include "RHI/ComPtr.h"

struct ID3D12Resource;

// Vertex and index buffers, and constant buffers that are set by their address, need no flag.
enum class PBufferUsage : uint8
{
    None = 0,
    ShaderResource = 1 << 0,
    UnorderedAccess = 1 << 1,

    // Shaders read it as a ConstantBuffer from ResourceDescriptorHeap. Size must be a multiple of
    // PDevice::ConstantBufferAlignment.
    ConstantBuffer = 1 << 2,
};
PE_ENUM_FLAGS(PBufferUsage);

struct PBufferDesc
{
    // In bytes. A multiple of Stride, or of 4 if Stride is 0.
    uint64 Size = 0;

    // Shaders see a StructuredBuffer with this element size, or a ByteAddressBuffer if it is 0.
    uint32 Stride = 0;
    PBufferUsage Usage = PBufferUsage::None;

    // Stays mapped in memory the CPU writes directly. The caller must not overwrite data the GPU still reads.
    // PCommandList::UploadBuffer() and UnorderedAccess are not available.
    bool bCpuWritable = false;
};

// Created and destroyed by PDevice.
class PBuffer
{
public:
    const PBufferDesc& GetDesc() const;
    const PString& GetName() const;

    // Index into ResourceDescriptorHeap in shaders, or PDevice::InvalidDescriptorIndex without the matching usage.
    uint32 GetShaderResourceIndex() const;
    uint32 GetUnorderedAccessIndex() const;
    uint32 GetConstantBufferIndex() const;

    uint64 GetGpuAddress() const;

    // Write only, because reading this memory is slow. Returns nullptr unless the buffer is bCpuWritable.
    void* GetMappedData() const;

    ID3D12Resource* GetNative() const;

private:
    friend class PCommandList;
    friend class PDevice;

    PBuffer(PComPtr<ID3D12Resource> Resource, const PBufferDesc& Desc, PStringView Name);

    PComPtr<ID3D12Resource> Resource;
    PBufferDesc Desc;
    PString Name;
    void* MappedData = nullptr;
    uint64 GpuAddress = 0;

    // PDevice::FrameNumber of the last PCommandList::UploadBuffer().
    uint64 LastUploadFrame = 0;
    uint32 ShaderResourceIndex;
    uint32 UnorderedAccessIndex;
    uint32 ConstantBufferIndex;
};

using PBufferHandle = PHandle<PBuffer>;
