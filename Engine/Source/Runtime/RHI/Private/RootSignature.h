#pragma once

#include "Core/CoreTypes.h"
#include "D3D12Common.h"
#include "RHI/ComPtr.h"

// The only root signature. Keep it in sync with Engine/Shaders/Public/Bindings.hlsl.
class PRootSignature
{
public:
    static constexpr uint32 DrawConstantsParameter = 0;
    static constexpr uint32 FrameConstantsParameter = 1;
    static constexpr uint32 ViewConstantsParameter = 2;
    static constexpr uint32 PassConstantsParameter = 3;

    static PComPtr<ID3D12RootSignature> Create(ID3D12Device* Device);
};
