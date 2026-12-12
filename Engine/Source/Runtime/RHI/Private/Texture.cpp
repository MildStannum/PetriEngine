#include "RHI/Texture.h"

#include "D3D12Common.h"
#include "RHI/Device.h"

#include <utility>

PTexture::PTexture(PComPtr<ID3D12Resource> InResource, const PTextureDesc& InDesc, PStringView InName)
    : Resource(std::move(InResource)),
      Desc(InDesc),
      Name(InName),
      ShaderResourceIndex(PDevice::InvalidDescriptorIndex),
      UnorderedAccessIndex(PDevice::InvalidDescriptorIndex),
      RenderTargetIndex(PDevice::InvalidDescriptorIndex),
      RawRenderTargetIndex(PDevice::InvalidDescriptorIndex),
      DepthStencilIndex(PDevice::InvalidDescriptorIndex)
{
}

const PTextureDesc& PTexture::GetDesc() const
{
    return Desc;
}

const PString& PTexture::GetName() const
{
    return Name;
}

PTextureState PTexture::GetState() const
{
    return State;
}

uint32 PTexture::GetShaderResourceIndex() const
{
    return ShaderResourceIndex;
}

uint32 PTexture::GetUnorderedAccessIndex() const
{
    return UnorderedAccessIndex;
}

ID3D12Resource* PTexture::GetNative() const
{
    return Resource.Get();
}
