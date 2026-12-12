#pragma once

#include "Core/Containers/StringView.h"
#include "RHI/ComPtr.h"

class PDevice;
struct ID3D12CommandAllocator;
struct ID3D12GraphicsCommandList7;

// Created closed. PDevice opens it in BeginFrame() and closes it in EndFrame().
class PCommandList
{
public:
    PCommandList(PDevice& Device, PStringView Name);
    ~PCommandList();

    PCommandList(const PCommandList&) = delete;
    PCommandList& operator=(const PCommandList&) = delete;

    ID3D12GraphicsCommandList7* GetNative() const;

private:
    friend class PDevice;

    void Reset(ID3D12CommandAllocator* Allocator);
    void Close();

    PComPtr<ID3D12GraphicsCommandList7> List;
};
