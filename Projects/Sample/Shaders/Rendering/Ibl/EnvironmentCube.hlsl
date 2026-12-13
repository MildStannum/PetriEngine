#include "/Project/Shaders/Rendering/Ibl/IblSampling.hlsl"
#include "Bindings.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;
    uint TargetIndex;
};

// Light that is much brighter than the rest, such as the sun, leaves spots in the blurred cubes.
float3 CompressHighlights(float3 Color)
{
    const float Limit = 10.0;
    const float Range = 5.0;
    const float Brightest = max(Color.r, max(Color.g, Color.b));
    const float Over = max(Brightest - Limit, 0.0);
    return Over > 0.0 ? Color * (Limit + Over * Range / (Over + Range)) / Brightest : Color;
}

// The source is a panorama. Its top row is +Z, and its middle column is +X with +Y to the right.
[numthreads(8, 8, 1)]
void ComputeMain(uint3 Texel : SV_DispatchThreadID)
{
    const Texture2D<float4> Source = ResourceDescriptorHeap[SourceIndex];
    RWTexture2DArray<float4> Target = ResourceDescriptorHeap[TargetIndex];
    float2 SourceSize;
    Source.GetDimensions(SourceSize.x, SourceSize.y);
    float3 Size;
    Target.GetDimensions(Size.x, Size.y, Size.z);

    const float3 Direction = GetCubeDirection(Texel, Size.x);
    float2 TexCoord;
    TexCoord.x = atan2(Direction.y, Direction.x) / (2.0 * PE_PI) + 0.5;
    TexCoord.y = acos(clamp(Direction.z, -1.0, 1.0)) / PE_PI;

    // A face covers a quarter of the width. The sampler wraps, but the top and the bottom must not mix.
    const float Mip = max(log2(SourceSize.x / (4.0 * Size.x)), 0.0);
    const float HalfTexel = 0.5 * exp2(ceil(Mip)) / SourceSize.y;
    TexCoord.y = clamp(TexCoord.y, HalfTexel, 1.0 - HalfTexel);
    const float3 Color = Source.SampleLevel(LinearWrapSampler, TexCoord, Mip).rgb;
    Target[Texel] = float4(CompressHighlights(Color), 1.0);
}
