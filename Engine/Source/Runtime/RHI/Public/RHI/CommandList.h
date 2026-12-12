#pragma once

#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "Core/Math/LinearColor.h"
#include "RHI/Buffer.h"
#include "RHI/ComPtr.h"
#include "RHI/Texture.h"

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

    // Issues a barrier for the whole texture. Does nothing if it is already in the state.
    void Transition(PTextureHandle Texture, PTextureState State);

    // The texture must be in the RenderTarget state.
    void ClearRenderTarget(PTextureHandle Texture, const PLinearColor& Color);

    // The texture must be in the DepthWrite state.
    void ClearDepth(PTextureHandle Texture, float Depth);

    // Also sets the viewport and the scissor rectangle to the size of Color.
    void SetRenderTargets(PTextureHandle Color, PTextureHandle Depth = PTextureHandle());

    // Copies Data, so it may be freed right after the call. Upload before the commands of this frame use the buffer.
    void UploadBuffer(PBufferHandle Buffer, uint64 Offset, const void* Data, uint64 Size);

    // Data holds the whole mip with RowPitch bytes per row. Leaves the texture in the CopyDest state.
    void UploadTexture(PTextureHandle Texture, int32 Mip, const void* Data, int32 RowPitch);

    ID3D12GraphicsCommandList7* GetNative() const;

private:
    friend class PDevice;

    void Reset(ID3D12CommandAllocator* Allocator);
    void Close();

    PDevice& Device;
    PComPtr<ID3D12GraphicsCommandList7> List;
};
