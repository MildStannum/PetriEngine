#include "Bindings.hlsl"

// Both are views of one mip.
cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;
    uint TargetIndex;
};

// The average of the four texels of the larger mip.
[numthreads(8, 8, 1)]
void ComputeMain(uint3 Texel : SV_DispatchThreadID)
{
    RWTexture2DArray<float4> Source = ResourceDescriptorHeap[SourceIndex];
    RWTexture2DArray<float4> Target = ResourceDescriptorHeap[TargetIndex];
    uint3 Size;
    Target.GetDimensions(Size.x, Size.y, Size.z);
    if (any(Texel.xy >= Size.xy))
    {
        return;
    }
    const uint3 First = uint3(Texel.xy * 2, Texel.z);
    const float4 Top = Source[First] + Source[First + uint3(1, 0, 0)];
    const float4 Bottom = Source[First + uint3(0, 1, 0)] + Source[First + uint3(1, 1, 0)];
    Target[Texel] = (Top + Bottom) * 0.25;
}
