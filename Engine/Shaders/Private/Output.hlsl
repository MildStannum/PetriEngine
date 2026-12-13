#include "Bindings.hlsl"
#include "Fullscreen.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;
};

// The fit of the ACES curve by Narkowicz, 2015. Maps 0 and above to 0 to 1.
float3 ToneMap(float3 Color)
{
    return saturate((Color * (2.51 * Color + 0.03)) / (Color * (2.43 * Color + 0.59) + 0.14));
}

float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    Texture2D<float4> Source = ResourceDescriptorHeap[SourceIndex];
    const float4 Color = Source.Sample(LinearClampSampler, Input.TexCoord);

    // The curve has no meaning below 0 and gives NaN for infinity. 65504 is the largest half.
    return float4(ToneMap(clamp(Color.rgb, 0.0, 65504.0)), Color.a);
}
