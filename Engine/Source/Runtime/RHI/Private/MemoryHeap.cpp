#include "RHI/MemoryHeap.h"

#include "D3D12Common.h"

#include <utility>

PMemoryHeap::PMemoryHeap(PComPtr<ID3D12Heap> InHeap, uint64 InSize, PStringView InName)
    : Heap(std::move(InHeap)),
      Size(InSize),
      Name(InName)
{
}

uint64 PMemoryHeap::GetSize() const
{
    return Size;
}

const PString& PMemoryHeap::GetName() const
{
    return Name;
}

ID3D12Heap* PMemoryHeap::GetNative() const
{
    return Heap.Get();
}
