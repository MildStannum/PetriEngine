#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "D3D12Common.h"
#include "RHI/ComPtr.h"

class PDevice;

// Fixed-size descriptor heap that hands out single slots.
class PDescriptorHeap
{
public:
    PDescriptorHeap(
        PDevice& Device, D3D12_DESCRIPTOR_HEAP_TYPE Type, int32 Count, bool bShaderVisible, PStringView Name);

    uint32 Allocate();
    void Free(uint32 Index);

    D3D12_CPU_DESCRIPTOR_HANDLE GetCpuHandle(uint32 Index) const;

    // Only for shader-visible heaps.
    D3D12_GPU_DESCRIPTOR_HANDLE GetGpuHandle(uint32 Index) const;

    ID3D12DescriptorHeap* GetNative() const;

private:
    PComPtr<ID3D12DescriptorHeap> Heap;
    PString Name;
    PArray<uint32> FreeIndices;
    D3D12_CPU_DESCRIPTOR_HANDLE CpuStart = {};
    D3D12_GPU_DESCRIPTOR_HANDLE GpuStart = {};
    uint32 Stride = 0;
    uint32 Capacity = 0;

    // Slots from here on were never handed out.
    uint32 NextIndex = 0;
    bool bShaderVisible = false;
};
