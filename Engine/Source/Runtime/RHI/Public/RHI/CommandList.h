#pragma once

#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "Core/Math/LinearColor.h"
#include "RHI/Buffer.h"
#include "RHI/ComPtr.h"
#include "RHI/Device.h"
#include "RHI/Pipeline.h"
#include "RHI/Texture.h"

#include <type_traits>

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

    // Call before a placed texture in the Inactive state is used. The texture holds anything after the call.
    // It becomes RenderTarget, DepthWrite or UnorderedAccess, the first of them that its usage has.
    void ActivateTexture(PTextureHandle Texture);

    // Call before another texture that shares the memory of this one is activated.
    // Its state becomes Inactive, and its content is lost.
    void DeactivateTexture(PTextureHandle Texture);

    // The texture must be in the RenderTarget state.
    void ClearRenderTarget(PTextureHandle Texture, const PLinearColor& Color);

    // The texture must be in the DepthWrite state.
    void ClearDepth(PTextureHandle Texture, float Depth);

    // Colors holds up to PGraphicsPipelineDesc::MaxColorTargets textures, and may be null without any. Then there must
    // be a depth target. Also sets the viewport and the scissor rectangle to the size of the targets.
    void SetRenderTargets(const PTextureHandle* Colors, int32 ColorCount, PTextureHandle Depth = PTextureHandle());

    // Only the pixels in the rectangle are drawn, until the targets are set again. Call it after SetRenderTargets().
    void SetScissor(int32 X, int32 Y, int32 Width, int32 Height);

    // Writes values as they are, without the sRGB conversion of the format. For UI colors that are already sRGB.
    // Only back buffers support it. Also sets the viewport and the scissor rectangle.
    void SetRawRenderTarget(PTextureHandle Color);

    // Sets the descriptor heap and the global root signature again, after code outside the RHI changed them.
    // All constants and the pipeline must be set again after the call.
    void ResetBindings();

    // Copies Data, so it may be freed right after the call. Upload before the commands of this frame use the buffer.
    void UploadBuffer(PBufferHandle Buffer, uint64 Offset, const void* Data, uint64 Size);

    // Waits for earlier writes to Source, also the ones of shaders. The sizes are in bytes.
    void CopyBuffer(PBufferHandle Dest, uint64 DestOffset, PBufferHandle Source, uint64 SourceOffset, uint64 Size);

    // Data holds the whole mip with RowPitch bytes per row. Leaves the texture in the CopyDest state.
    void UploadTexture(PTextureHandle Texture, int32 Mip, const void* Data, int32 RowPitch);

    // Makes later commands wait for earlier writes. The texture must be in the UnorderedAccess state.
    void UnorderedAccessBarrier(PTextureHandle Texture);

    // Makes later commands that read the buffer wait for the writes of shaders. Call it once after the last write of
    // the frame. The next frame can write again.
    void FinishBufferWrites(PBufferHandle Buffer);

    void SetPipeline(PPipelineHandle Pipeline);
    void SetComputePipeline(PComputePipelineHandle Pipeline);

    // Small values that change per draw or dispatch, such as descriptor indices.
    // Like the constants below, they are set for both graphics and compute.
    template <typename ConstantsType>
    void SetDrawConstants(const ConstantsType& Constants)
    {
        SetGraphicsDrawConstants(Constants);
        SetComputeDrawConstantValues(&Constants, sizeof(ConstantsType) / sizeof(uint32));
    }

    // Only for graphics. For many draws in a row, because each call costs as much as a draw.
    template <typename ConstantsType>
    void SetGraphicsDrawConstants(const ConstantsType& Constants)
    {
        static_assert(std::is_trivially_copyable_v<ConstantsType>);
        static_assert(sizeof(ConstantsType) % sizeof(uint32) == 0);
        static_assert(sizeof(ConstantsType) <= PDevice::DrawConstantCount * sizeof(uint32));
        SetGraphicsDrawConstantValues(&Constants, sizeof(ConstantsType) / sizeof(uint32));
    }

    // The address must be a multiple of PDevice::ConstantBufferAlignment.
    void SetFrameConstants(uint64 GpuAddress);
    void SetViewConstants(uint64 GpuAddress);
    void SetPassConstants(uint64 GpuAddress);

    // For the elements of the PVertexLayout with this stream. The stride of the buffer is the size of a vertex.
    void SetVertexBuffer(int32 Stream, PBufferHandle Buffer);

    // The stride of the buffer selects 16-bit or 32-bit indices.
    void SetIndexBuffer(PBufferHandle Buffer);

    void Dispatch(int32 GroupCountX, int32 GroupCountY, int32 GroupCountZ = 1);
    void Draw(int32 VertexCount, int32 InstanceCount = 1, int32 FirstVertex = 0);
    void DrawIndexed(int32 IndexCount, int32 InstanceCount = 1, int32 FirstIndex = 0, int32 BaseVertex = 0);

    // Graphics debuggers show the commands until EndMarker() under the name. Markers can nest.
    void BeginMarker(PStringView Name);
    void EndMarker();

    // Records when the GPU reaches this point. Returns the index for PDevice::GetTimestampSeconds(), or IndexNone if
    // the frame already has PDevice::MaxTimestampCount.
    int32 WriteTimestamp();

    ID3D12GraphicsCommandList7* GetNative() const;

private:
    friend class PDevice;

    void Reset(ID3D12CommandAllocator* Allocator);
    void Close();
    void SetViewport(int32 Width, int32 Height);
    void SetGraphicsDrawConstantValues(const void* Values, uint32 Count);
    void SetComputeDrawConstantValues(const void* Values, uint32 Count);

    PDevice& Device;
    PComPtr<ID3D12GraphicsCommandList7> List;

    // Markers without EndMarker() yet.
    int32 MarkerDepth = 0;
};
