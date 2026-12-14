#pragma once

#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "RHI/ComPtr.h"
#include "RHI/PixelFormat.h"

#include <initializer_list>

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

enum class PBlendFactor : uint8
{
    Zero,
    One,
    SourceColor,
    InverseSourceColor,
    SourceAlpha,
    InverseSourceAlpha,
    DestColor,
    InverseDestColor,
    DestAlpha,
    InverseDestAlpha,
};

// Result = Source * source factor + Dest * dest factor, where Dest is in the render target.
struct PBlendDesc
{
    // Takes the part of the source that its alpha says, and keeps the alpha of the target.
    static PBlendDesc AlphaBlend();

    // Adds the color of the source, and keeps the alpha of the target.
    static PBlendDesc Additive();

    uint64 GetHash() const;
    friend bool operator==(const PBlendDesc&, const PBlendDesc&) = default;

    // The source replaces the target if it is false.
    bool bEnabled = false;
    PBlendFactor SourceColor = PBlendFactor::One;
    PBlendFactor DestColor = PBlendFactor::Zero;

    // D3D12 refuses the factors of colors for these two.
    PBlendFactor SourceAlpha = PBlendFactor::One;
    PBlendFactor DestAlpha = PBlendFactor::Zero;
};

enum class PVertexFormat : uint8
{
    Float2,
    Float3,
    Float4,

    // Four bytes that the shader reads as a float4 from 0 to 1.
    Unorm8x4,
};

struct PVertexElement
{
    // The semantic in the shader without its index: "TEXCOORD" for TEXCOORD0.
    PName Semantic;
    uint8 SemanticIndex = 0;
    PVertexFormat Format = PVertexFormat::Float3;

    // The slot of PCommandList::SetVertexBuffer().
    uint8 Stream = 0;

    // In bytes from the start of the vertex in the stream.
    uint16 Offset = 0;

    friend bool operator==(const PVertexElement&, const PVertexElement&) = default;
};

// Empty means the pipeline has no vertex buffers.
struct PVertexLayout
{
    static constexpr int32 MaxElements = 8;
    static constexpr int32 MaxStreams = 4;

    PVertexLayout() = default;
    PVertexLayout(std::initializer_list<PVertexElement> Items);

    uint64 GetHash() const;
    friend bool operator==(const PVertexLayout&, const PVertexLayout&) = default;

    PVertexElement Elements[MaxElements];
    int32 ElementCount = 0;
};

struct PGraphicsPipelineDesc
{
    // The limit of D3D12.
    static constexpr int32 MaxColorTargets = 8;

    // Up to the first Unknown.
    int32 GetColorCount() const;

    PShaderBytecode VertexShader;

    // Only needed with a color target.
    PShaderBytecode PixelShader;

    // Must have every input of the vertex shader, except the system values.
    PVertexLayout VertexLayout;

    // Must match the render targets the pipeline draws to. The first Unknown ends them.
    PPixelFormat ColorFormats[MaxColorTargets] = {};

    // Unknown means no depth target, which needs a color target. The depth settings are ignored then.
    PPixelFormat DepthFormat = PPixelFormat::Unknown;

    // Clockwise triangles are front faces.
    PCullMode CullMode = PCullMode::Back;
    bool bDepthTest = true;
    bool bDepthWrite = true;

    // Nearer is greater with reverse-Z.
    PCompareFunction DepthCompare = PCompareFunction::GreaterEqual;

    // Added to the depth as D3D12 defines them, so negative values move away from the camera with reverse-Z.
    int32 DepthBias = 0;
    float SlopeScaledDepthBias = 0.0f;

    // Without it, triangles outside of the near and the far plane are drawn with their depth clamped.
    bool bDepthClip = true;

    // For all color targets.
    PBlendDesc Blend;
};

// Draws triangle lists with the global root signature. Created and destroyed by PDevice.
class PGraphicsPipeline
{
public:
    PGraphicsPipeline(PGraphicsPipeline&& Other) noexcept;
    ~PGraphicsPipeline();

    PGraphicsPipeline& operator=(PGraphicsPipeline&& Other) noexcept;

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
    PComputePipeline(PComputePipeline&& Other) noexcept;
    ~PComputePipeline();

    PComputePipeline& operator=(PComputePipeline&& Other) noexcept;

    const PString& GetName() const;
    ID3D12PipelineState* GetNative() const;

private:
    friend class PDevice;

    PComputePipeline(PComPtr<ID3D12PipelineState> State, PStringView Name);

    PComPtr<ID3D12PipelineState> State;
    PString Name;
};

using PComputePipelineHandle = PHandle<PComputePipeline>;
