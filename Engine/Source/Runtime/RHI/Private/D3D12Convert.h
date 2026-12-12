#pragma once

#include "D3D12Common.h"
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
            case PPixelFormat::R8G8B8A8Unorm:
                return DXGI_FORMAT_R8G8B8A8_UNORM;
            case PPixelFormat::R8G8B8A8UnormSrgb:
                return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            case PPixelFormat::R16G16B16A16Float:
                return DXGI_FORMAT_R16G16B16A16_FLOAT;
            case PPixelFormat::R32Float:
                return DXGI_FORMAT_R32_FLOAT;
            case PPixelFormat::D32Float:
                return DXGI_FORMAT_D32_FLOAT;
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
        }
        return {};
    }
};
