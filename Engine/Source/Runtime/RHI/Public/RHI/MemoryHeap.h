#pragma once

#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "RHI/ComPtr.h"

struct ID3D12Heap;

// A block of GPU memory that textures are placed in. Created and destroyed by PDevice.
class PMemoryHeap
{
public:
    uint64 GetSize() const;
    const PString& GetName() const;
    ID3D12Heap* GetNative() const;

private:
    friend class PDevice;

    PMemoryHeap(PComPtr<ID3D12Heap> Heap, uint64 Size, PStringView Name);

    PComPtr<ID3D12Heap> Heap;
    uint64 Size;
    PString Name;
};

using PMemoryHeapHandle = PHandle<PMemoryHeap>;
