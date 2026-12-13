#include "RHI/Texture.h"

#include "Core/Assert.h"
#include "D3D12Common.h"
#include "RHI/Device.h"

#include <utility>

PTexture::PTexture(PComPtr<ID3D12Resource> InResource, const PTextureDesc& InDesc, PStringView InName)
    : Resource(std::move(InResource)),
      Desc(InDesc),
      Name(InName),
      ShaderResourceIndex(PDevice::InvalidDescriptorIndex),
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

uint32 PTexture::GetUnorderedAccessIndex(int32 Mip) const
{
    PE_ASSERT(Mip >= 0 && Mip < Desc.MipCount);
    return UnorderedAccessIndices.IsEmpty() ? PDevice::InvalidDescriptorIndex : UnorderedAccessIndices[Mip];
}

ID3D12Resource* PTexture::GetNative() const
{
    return Resource.Get();
}
