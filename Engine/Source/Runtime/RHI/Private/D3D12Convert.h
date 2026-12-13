#pragma once

#include "D3D12Common.h"
#include "RHI/Pipeline.h"
#include "RHI/PixelFormat.h"
#include "RHI/Texture.h"

struct PBarrierState
{
    D3D12_BARRIER_SYNC Sync = D3D12_BARRIER_SYNC_NONE;
    D3D12_BARRIER_ACCESS Access = D3D12_BARRIER_ACCESS_NO_ACCESS;
    D3D12_BARRIER_LAYOUT Layout = D3D12_BARRIER_LAYOUT_COMMON;
};

class PD3D12Convert
{
public:
    static DXGI_FORMAT ToFormat(PPixelFormat Format)
    {
        switch (Format)
        {
            case PPixelFormat::Unknown:
                return DXGI_FORMAT_UNKNOWN;
            case PPixelFormat::R8Unorm:
                return DXGI_FORMAT_R8_UNORM;
            case PPixelFormat::R8G8Unorm:
                return DXGI_FORMAT_R8G8_UNORM;
            case PPixelFormat::R16Float:
                return DXGI_FORMAT_R16_FLOAT;
            case PPixelFormat::R16G16Float:
                return DXGI_FORMAT_R16G16_FLOAT;
            case PPixelFormat::R11G11B10Float:
                return DXGI_FORMAT_R11G11B10_FLOAT;
            case PPixelFormat::R10G10B10A2Unorm:
                return DXGI_FORMAT_R10G10B10A2_UNORM;
            case PPixelFormat::R8G8B8A8Unorm:
                return DXGI_FORMAT_R8G8B8A8_UNORM;
            case PPixelFormat::R8G8B8A8UnormSrgb:
                return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            case PPixelFormat::R16G16Unorm:
                return DXGI_FORMAT_R16G16_UNORM;
            case PPixelFormat::R16G16B16A16Float:
                return DXGI_FORMAT_R16G16B16A16_FLOAT;
            case PPixelFormat::R32Float:
                return DXGI_FORMAT_R32_FLOAT;
            case PPixelFormat::R32Uint:
                return DXGI_FORMAT_R32_UINT;
            case PPixelFormat::D32Float:
                return DXGI_FORMAT_D32_FLOAT;
            case PPixelFormat::BC5Unorm:
                return DXGI_FORMAT_BC5_UNORM;
            case PPixelFormat::BC6HUf16:
                return DXGI_FORMAT_BC6H_UF16;
            case PPixelFormat::BC7Unorm:
                return DXGI_FORMAT_BC7_UNORM;
            case PPixelFormat::BC7UnormSrgb:
                return DXGI_FORMAT_BC7_UNORM_SRGB;
        }
        return DXGI_FORMAT_UNKNOWN;
    }

    // A depth texture that shaders also read needs a typeless resource.
    static DXGI_FORMAT ToResourceFormat(PPixelFormat Format, PTextureUsage Usage)
    {
        if (Format == PPixelFormat::D32Float &&
            PEnumFlags::HasAll(Usage, PTextureUsage::DepthStencil | PTextureUsage::ShaderResource))
        {
            return DXGI_FORMAT_R32_TYPELESS;
        }
        return ToFormat(Format);
    }

    static DXGI_FORMAT ToShaderResourceFormat(PPixelFormat Format)
    {
        return Format == PPixelFormat::D32Float ? DXGI_FORMAT_R32_FLOAT : ToFormat(Format);
    }

    static DXGI_FORMAT ToFormat(PVertexFormat Format)
    {
        switch (Format)
        {
            case PVertexFormat::Float2:
                return DXGI_FORMAT_R32G32_FLOAT;
            case PVertexFormat::Float3:
                return DXGI_FORMAT_R32G32B32_FLOAT;
            case PVertexFormat::Float4:
                return DXGI_FORMAT_R32G32B32A32_FLOAT;
            case PVertexFormat::Unorm8x4:
                return DXGI_FORMAT_R8G8B8A8_UNORM;
        }
        return DXGI_FORMAT_UNKNOWN;
    }

    static D3D12_CULL_MODE ToCullMode(PCullMode Mode)
    {
        switch (Mode)
        {
            case PCullMode::None:
                return D3D12_CULL_MODE_NONE;
            case PCullMode::Front:
                return D3D12_CULL_MODE_FRONT;
            case PCullMode::Back:
                return D3D12_CULL_MODE_BACK;
        }
        return D3D12_CULL_MODE_NONE;
    }

    static D3D12_BLEND ToBlend(PBlendFactor Factor)
    {
        switch (Factor)
        {
            case PBlendFactor::Zero:
                return D3D12_BLEND_ZERO;
            case PBlendFactor::One:
                return D3D12_BLEND_ONE;
            case PBlendFactor::SourceColor:
                return D3D12_BLEND_SRC_COLOR;
            case PBlendFactor::InverseSourceColor:
                return D3D12_BLEND_INV_SRC_COLOR;
            case PBlendFactor::SourceAlpha:
                return D3D12_BLEND_SRC_ALPHA;
            case PBlendFactor::InverseSourceAlpha:
                return D3D12_BLEND_INV_SRC_ALPHA;
            case PBlendFactor::DestColor:
                return D3D12_BLEND_DEST_COLOR;
            case PBlendFactor::InverseDestColor:
                return D3D12_BLEND_INV_DEST_COLOR;
            case PBlendFactor::DestAlpha:
                return D3D12_BLEND_DEST_ALPHA;
            case PBlendFactor::InverseDestAlpha:
                return D3D12_BLEND_INV_DEST_ALPHA;
        }
        return D3D12_BLEND_ONE;
    }

    static D3D12_COMPARISON_FUNC ToComparisonFunction(PCompareFunction Function)
    {
        switch (Function)
        {
            case PCompareFunction::Never:
                return D3D12_COMPARISON_FUNC_NEVER;
            case PCompareFunction::Less:
                return D3D12_COMPARISON_FUNC_LESS;
            case PCompareFunction::Equal:
                return D3D12_COMPARISON_FUNC_EQUAL;
            case PCompareFunction::LessEqual:
                return D3D12_COMPARISON_FUNC_LESS_EQUAL;
            case PCompareFunction::Greater:
                return D3D12_COMPARISON_FUNC_GREATER;
            case PCompareFunction::NotEqual:
                return D3D12_COMPARISON_FUNC_NOT_EQUAL;
            case PCompareFunction::GreaterEqual:
                return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
            case PCompareFunction::Always:
                return D3D12_COMPARISON_FUNC_ALWAYS;
        }
        return D3D12_COMPARISON_FUNC_ALWAYS;
    }

    static PBarrierState ToBarrierState(PTextureState State)
    {
        switch (State)
        {
            case PTextureState::Common:
                return {D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS, D3D12_BARRIER_LAYOUT_COMMON};
            case PTextureState::RenderTarget:
                return {
                    D3D12_BARRIER_SYNC_RENDER_TARGET,
                    D3D12_BARRIER_ACCESS_RENDER_TARGET,
                    D3D12_BARRIER_LAYOUT_RENDER_TARGET};
            case PTextureState::DepthWrite:
                return {
                    D3D12_BARRIER_SYNC_DEPTH_STENCIL,
                    D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE,
                    D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE};
            case PTextureState::ShaderResource:
                return {
                    D3D12_BARRIER_SYNC_ALL_SHADING,
                    D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                    D3D12_BARRIER_LAYOUT_SHADER_RESOURCE};
            case PTextureState::CopyDest:
                return {D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_DEST, D3D12_BARRIER_LAYOUT_COPY_DEST};
            case PTextureState::UnorderedAccess:
                return {
                    D3D12_BARRIER_SYNC_ALL_SHADING,
                    D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
                    D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS};
            case PTextureState::Inactive:
                return {D3D12_BARRIER_SYNC_ALL, D3D12_BARRIER_ACCESS_NO_ACCESS, D3D12_BARRIER_LAYOUT_UNDEFINED};
        }
        return {};
    }
};
