#pragma once

#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "RHI/ComPtr.h"
#include "RHI/PixelFormat.h"

struct ID3D12PipelineState;

// DXIL compiled by DXC. Only needs to live until the pipeline is created.
struct PShaderBytecode
{
    const void* Data = nullptr;
    uint64 Size = 0;
};

enum class PCullMode : uint8
{
    None,
    Front,
    Back,
};

enum class PCompareFunction : uint8
{
    Never,
    Less,
    Equal,
    LessEqual,
    Greater,
    NotEqual,
    GreaterEqual,
    Always,
};

struct PGraphicsPipelineDesc
{
    PShaderBytecode VertexShader;
    PShaderBytecode PixelShader;

    // Must match the render targets the pipeline draws to.
    PPixelFormat ColorFormat = PPixelFormat::Unknown;

    // Unknown means no depth target. The depth settings are ignored then.
    PPixelFormat DepthFormat = PPixelFormat::Unknown;

    // Clockwise triangles are front faces.
    PCullMode CullMode = PCullMode::Back;
    bool bDepthTest = true;
    bool bDepthWrite = true;

    // Nearer is greater with reverse-Z.
    PCompareFunction DepthCompare = PCompareFunction::GreaterEqual;
};

// Draws triangle lists with the global root signature. Created and destroyed by PDevice.
class PGraphicsPipeline
{
public:
    const PString& GetName() const;
    ID3D12PipelineState* GetNative() const;

private:
    friend class PDevice;

    PGraphicsPipeline(PComPtr<ID3D12PipelineState> State, PStringView Name);

    PComPtr<ID3D12PipelineState> State;
    PString Name;
};

using PPipelineHandle = PHandle<PGraphicsPipeline>;

struct PComputePipelineDesc
{
    PShaderBytecode ComputeShader;
};

// Runs compute shaders with the global root signature. Created and destroyed by PDevice.
class PComputePipeline
{
public:
    const PString& GetName() const;
    ID3D12PipelineState* GetNative() const;

private:
    friend class PDevice;

    PComputePipeline(PComPtr<ID3D12PipelineState> State, PStringView Name);

    PComPtr<ID3D12PipelineState> State;
    PString Name;
};

using PComputePipelineHandle = PHandle<PComputePipeline>;
