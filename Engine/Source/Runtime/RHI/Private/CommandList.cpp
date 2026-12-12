#include "RHI/CommandList.h"

#include "Core/Containers/WideString.h"
#include "Core/Platform/HResult.h"
#include "D3D12Common.h"
#include "RHI/Device.h"

PCommandList::PCommandList(PDevice& Device, PStringView Name)
{
    PE_CHECK_HR(Device.GetNative()->CreateCommandList1(
        0, D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_FLAG_NONE, IID_PPV_ARGS(List.GetAddressOf())));
    List->SetName(PWideString(Name).CStr());
}

PCommandList::~PCommandList() = default;

ID3D12GraphicsCommandList7* PCommandList::GetNative() const
{
    return List.Get();
}

void PCommandList::Reset(ID3D12CommandAllocator* Allocator)
{
    PE_CHECK_HR(List->Reset(Allocator, nullptr));
}

void PCommandList::Close()
{
    PE_CHECK_HR(List->Close());
}
