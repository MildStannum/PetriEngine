#include "RootSignature.h"

#include "Core/Platform/HResult.h"
#include "RHI/Device.h"
#include "RHI/RHILog.h"

namespace
{
D3D12_ROOT_PARAMETER1 MakeConstantBufferParameter(uint32 Register)
{
    D3D12_ROOT_PARAMETER1 Parameter = {};
    Parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    Parameter.Descriptor.ShaderRegister = Register;
    Parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    return Parameter;
}

D3D12_STATIC_SAMPLER_DESC MakeSampler(
    uint32 Register,
    D3D12_FILTER Filter,
    D3D12_TEXTURE_ADDRESS_MODE AddressMode,
    D3D12_COMPARISON_FUNC Comparison = D3D12_COMPARISON_FUNC_NEVER)
{
    D3D12_STATIC_SAMPLER_DESC Sampler = {};
    Sampler.Filter = Filter;
    Sampler.AddressU = AddressMode;
    Sampler.AddressV = AddressMode;
    Sampler.AddressW = AddressMode;
    Sampler.MaxAnisotropy = Filter == D3D12_FILTER_ANISOTROPIC ? 16 : 1;
    Sampler.ComparisonFunc = Comparison;
    Sampler.MaxLOD = D3D12_FLOAT32_MAX;
    Sampler.ShaderRegister = Register;
    Sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    return Sampler;
}
}

PComPtr<ID3D12RootSignature> PRootSignature::Create(ID3D12Device* Device)
{
    D3D12_ROOT_PARAMETER1 Parameters[4] = {};
    Parameters[DrawConstantsParameter].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    Parameters[DrawConstantsParameter].Constants.ShaderRegister = 0;
    Parameters[DrawConstantsParameter].Constants.Num32BitValues = PDevice::DrawConstantCount;
    Parameters[DrawConstantsParameter].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    Parameters[FrameConstantsParameter] = MakeConstantBufferParameter(1);
    Parameters[ViewConstantsParameter] = MakeConstantBufferParameter(2);
    Parameters[PassConstantsParameter] = MakeConstantBufferParameter(3);

    const D3D12_STATIC_SAMPLER_DESC Samplers[] = {
        MakeSampler(0, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP),
        MakeSampler(1, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_WRAP),
        MakeSampler(2, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP),
        MakeSampler(3, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_WRAP),
        MakeSampler(4, D3D12_FILTER_ANISOTROPIC, D3D12_TEXTURE_ADDRESS_MODE_WRAP),
        MakeSampler(
            5,
            D3D12_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR,
            D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            D3D12_COMPARISON_FUNC_GREATER_EQUAL),
    };

    D3D12_VERSIONED_ROOT_SIGNATURE_DESC Desc = {};
    Desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    Desc.Desc_1_1.NumParameters = ARRAYSIZE(Parameters);
    Desc.Desc_1_1.pParameters = Parameters;
    Desc.Desc_1_1.NumStaticSamplers = ARRAYSIZE(Samplers);
    Desc.Desc_1_1.pStaticSamplers = Samplers;
    Desc.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                          D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED;

    PComPtr<ID3DBlob> Blob;
    PComPtr<ID3DBlob> Errors;
    const HRESULT Result = D3D12SerializeVersionedRootSignature(&Desc, Blob.GetAddressOf(), Errors.GetAddressOf());
    if (FAILED(Result) && Errors)
    {
        PE_LOG(LogRHI, Error, "{}", static_cast<const char*>(Errors->GetBufferPointer()));
    }
    PE_CHECK_HR(Result);

    PComPtr<ID3D12RootSignature> RootSignature;
    PE_CHECK_HR(Device->CreateRootSignature(
        0, Blob->GetBufferPointer(), Blob->GetBufferSize(), IID_PPV_ARGS(RootSignature.GetAddressOf())));
    RootSignature->SetName(L"Global Root Signature");
    return RootSignature;
}
