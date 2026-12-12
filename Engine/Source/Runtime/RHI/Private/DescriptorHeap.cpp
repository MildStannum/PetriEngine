#include "DescriptorHeap.h"

#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "RHI/Device.h"
#include "RHI/RHILog.h"

PDescriptorHeap::PDescriptorHeap(
    PDevice& Device, D3D12_DESCRIPTOR_HEAP_TYPE Type, int32 Count, bool bInShaderVisible, PStringView InName)
    : Name(InName),
      Capacity(static_cast<uint32>(Count)),
      bShaderVisible(bInShaderVisible)
{
    D3D12_DESCRIPTOR_HEAP_DESC Desc = {};
    Desc.Type = Type;
    Desc.NumDescriptors = Capacity;
    Desc.Flags = bShaderVisible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    PE_CHECK_HR(Device.GetNative()->CreateDescriptorHeap(&Desc, IID_PPV_ARGS(Heap.GetAddressOf())));
    Heap->SetName(PWideString(Name).CStr());

    Stride = Device.GetNative()->GetDescriptorHandleIncrementSize(Type);
    CpuStart = Heap->GetCPUDescriptorHandleForHeapStart();
    if (bShaderVisible)
    {
        GpuStart = Heap->GetGPUDescriptorHandleForHeapStart();
    }
}

uint32 PDescriptorHeap::Allocate()
{
    if (!FreeIndices.IsEmpty())
    {
        return FreeIndices.Pop();
    }
    if (NextIndex == Capacity)
    {
        PE_LOG(LogRHI, Fatal, "{} is full ({} descriptors)", Name, Capacity);
    }
    return NextIndex++;
}

void PDescriptorHeap::Free(uint32 Index)
{
    PE_ASSERT(Index < NextIndex);
    FreeIndices.Add(Index);
}

D3D12_CPU_DESCRIPTOR_HANDLE PDescriptorHeap::GetCpuHandle(uint32 Index) const
{
    PE_ASSERT(Index < NextIndex);
    return {CpuStart.ptr + static_cast<SIZE_T>(Index) * Stride};
}

D3D12_GPU_DESCRIPTOR_HANDLE PDescriptorHeap::GetGpuHandle(uint32 Index) const
{
    PE_ASSERT(bShaderVisible && Index < NextIndex);
    return {GpuStart.ptr + static_cast<uint64>(Index) * Stride};
}

ID3D12DescriptorHeap* PDescriptorHeap::GetNative() const
{
    return Heap.Get();
}
