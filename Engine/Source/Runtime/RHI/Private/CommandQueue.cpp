#include "RHI/CommandQueue.h"

#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "D3D12Common.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

PCommandQueue::PCommandQueue(PDevice& Device, PStringView Name)
{
    D3D12_COMMAND_QUEUE_DESC Desc = {};
    Desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    PE_CHECK_HR(Device.GetNative()->CreateCommandQueue(&Desc, IID_PPV_ARGS(Queue.GetAddressOf())));
    Queue->SetName(PWideString(Name).CStr());

    PE_CHECK_HR(Device.GetNative()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(Fence.GetAddressOf())));
    Fence->SetName(PWideString(PString::Format("{} Fence", Name)).CStr());
}

PCommandQueue::~PCommandQueue() = default;

uint64 PCommandQueue::Execute(PCommandList& List)
{
    ID3D12CommandList* const NativeList = List.GetNative();
    Queue->ExecuteCommandLists(1, &NativeList);
    return Signal();
}

uint64 PCommandQueue::Signal()
{
    ++LastSignaledValue;
    PE_CHECK_HR(Queue->Signal(Fence.Get(), LastSignaledValue));
    return LastSignaledValue;
}

bool PCommandQueue::IsFenceComplete(uint64 Value) const
{
    return Fence->GetCompletedValue() >= Value;
}

void PCommandQueue::WaitForFence(uint64 Value)
{
    if (!IsFenceComplete(Value))
    {
        // Without an event, the call itself blocks until the fence reaches the value.
        PE_CHECK_HR(Fence->SetEventOnCompletion(Value, nullptr));
    }
}

void PCommandQueue::WaitIdle()
{
    WaitForFence(Signal());
}

ID3D12CommandQueue* PCommandQueue::GetNative() const
{
    return Queue.Get();
}
