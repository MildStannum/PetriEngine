#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/EnumFlags.h"
#include "Core/Math/LinearColor.h"
#include "RHI/ComPtr.h"
#include "RHI/PixelFormat.h"

struct ID3D12Resource;

enum class PTextureUsage : uint8
{
    None = 0,
    ShaderResource = 1 << 0,
    RenderTarget = 1 << 1,
    DepthStencil = 1 << 2,
    UnorderedAccess = 1 << 3,
};
PE_ENUM_FLAGS(PTextureUsage);

enum class PTextureState : uint8
{
    // Initial state, and the state for presenting a back buffer.
    // Must be the last state in a frame: the texture cannot be used or transitioned again until the next frame.
    Common,
    RenderTarget,
    DepthWrite,
    ShaderResource,
    CopyDest,

    // Shaders read and write the texture.
    UnorderedAccess,

    // Only for placed textures. Another texture may use the memory. See PCommandList::ActivateTexture().
    Inactive,
};

struct PTextureDesc
{
    int32 Width = 1;
    int32 Height = 1;
    int32 MipCount = 1;
    PPixelFormat Format = PPixelFormat::Unknown;
    PTextureUsage Usage = PTextureUsage::ShaderResource;

    // Six square faces in the order +X, -X, +Y, -Y, +Z, -Z. Only for ShaderResource and UnorderedAccess.
    bool bCube = false;

    // Shaders read the stored sRGB values without the conversion to linear, and 1 as alpha. ImGui shows such textures
    // as they are. Only for R8G8B8A8UnormSrgb.
    bool bReadStoredValues = false;

    // Shaders read 1 as alpha.
    bool bIgnoreAlpha = false;

    // Clearing to these values is fast. The debug layer warns about other values.
    PLinearColor ClearColor = {0.0f, 0.0f, 0.0f, 1.0f};
    float ClearDepth = 0.0f;
};

// A 2D texture or a cube. Created and destroyed by PDevice.
class PTexture
{
public:
    const PTextureDesc& GetDesc() const;
    const PString& GetName() const;
    PTextureState GetState() const;

    // Index into ResourceDescriptorHeap in shaders, or PDevice::InvalidDescriptorIndex without the matching usage.
    // The shader resource has all mips: Texture2D, or TextureCube for a cube.
    uint32 GetShaderResourceIndex() const;

    // Of one mip: RWTexture2D, or RWTexture2DArray with the six faces for a cube.
    uint32 GetUnorderedAccessIndex(int32 Mip = 0) const;

    ID3D12Resource* GetNative() const;

private:
    friend class PCommandList;
    friend class PDevice;

    PTexture(PComPtr<ID3D12Resource> Resource, const PTextureDesc& Desc, PStringView Name);

    PComPtr<ID3D12Resource> Resource;
    PTextureDesc Desc;
    PString Name;
    PTextureState State = PTextureState::Common;
    uint32 ShaderResourceIndex;

    // For each mip. Empty without the usage.
    PArray<uint32> UnorderedAccessIndices;
    uint32 RenderTargetIndex;

    // Only for back buffers.
    uint32 RawRenderTargetIndex;
    uint32 DepthStencilIndex;
};

using PTextureHandle = PHandle<PTexture>;
