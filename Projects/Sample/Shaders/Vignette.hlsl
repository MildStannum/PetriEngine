#include "Bindings.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint ColorIndex;
};

// How much the corners darken, from 0 to 1.
static const float Strength = 0.7;

// Darkens the edges of the texture in place.
[numthreads(8, 8, 1)]
void ComputeMain(uint3 PixelId : SV_DispatchThreadID)
{
    RWTexture2D<float4> Color = ResourceDescriptorHeap[ColorIndex];
    uint2 Size;
    Color.GetDimensions(Size.x, Size.y);
    if (any(PixelId.xy >= Size))
    {
        return;
    }

    // The squared length is 2 at the corners.
    const float2 Position = (float2(PixelId.xy) + 0.5) / float2(Size) * 2.0 - 1.0;
    Color[PixelId.xy].rgb *= 1.0 - Strength * 0.5 * dot(Position, Position);
}
