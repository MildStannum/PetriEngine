#pragma once

#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "RHI/ComPtr.h"

class PCommandList;
class PDevice;
struct ID3D12CommandQueue;
struct ID3D12Fence;

// Graphics queue with a fence that counts submissions.
class PCommandQueue
{
public:
    PCommandQueue(PDevice& Device, PStringView Name);
    ~PCommandQueue();

    PCommandQueue(const PCommandQueue&) = delete;
    PCommandQueue& operator=(const PCommandQueue&) = delete;

    // Submits a closed list. Returns the fence value that marks its completion.
    uint64 Execute(PCommandList& List);

    // Returns the value the fence reaches once the GPU finishes all work submitted so far.
    uint64 Signal();

    bool IsFenceComplete(uint64 Value) const;
    void WaitForFence(uint64 Value);
    void WaitIdle();

    ID3D12CommandQueue* GetNative() const;

private:
    PComPtr<ID3D12CommandQueue> Queue;
    PComPtr<ID3D12Fence> Fence;
    uint64 LastSignaledValue = 0;
};
