#include "RHI/Buffer.h"

#include "Core/Platform/HResult.h"
#include "D3D12Common.h"
#include "RHI/Device.h"

#include <utility>

PBuffer::PBuffer(PComPtr<ID3D12Resource> InResource, const PBufferDesc& InDesc, PStringView InName)
    : Resource(std::move(InResource)),
      Desc(InDesc),
      Name(InName),
      GpuAddress(Resource->GetGPUVirtualAddress()),
      ShaderResourceIndex(PDevice::InvalidDescriptorIndex),
      UnorderedAccessIndex(PDevice::InvalidDescriptorIndex),
      ConstantBufferIndex(PDevice::InvalidDescriptorIndex)
{
    if (Desc.bCpuWritable)
    {
        // An empty range tells that the CPU does not read the memory.
        const D3D12_RANGE ReadRange = {0, 0};
        PE_CHECK_HR(Resource->Map(0, &ReadRange, &MappedData));
    }
    else if (Desc.bCpuReadable)
    {
        PE_CHECK_HR(Resource->Map(0, nullptr, &MappedData));
    }
}

const PBufferDesc& PBuffer::GetDesc() const
{
    return Desc;
}

const PString& PBuffer::GetName() const
{
    return Name;
}

uint32 PBuffer::GetShaderResourceIndex() const
{
    return ShaderResourceIndex;
}

uint32 PBuffer::GetUnorderedAccessIndex() const
{
    return UnorderedAccessIndex;
}

uint32 PBuffer::GetConstantBufferIndex() const
{
    return ConstantBufferIndex;
}

uint64 PBuffer::GetGpuAddress() const
{
    return GpuAddress;
}

void* PBuffer::GetMappedData() const
{
    return MappedData;
}

ID3D12Resource* PBuffer::GetNative() const
{
    return Resource.Get();
}
