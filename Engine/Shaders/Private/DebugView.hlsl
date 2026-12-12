#include "Bindings.hlsl"
#include "Fullscreen.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;

    // PDebugViewChannel
    uint Channel;
    float Min;
    float Max;
};

float3 EncodeSrgb(float3 Color)
{
    const float3 Low = Color * 12.92;
    const float3 High = 1.055 * pow(Color, 1.0 / 2.4) - 0.055;
    return select(Color <= 0.0031308, Low, High);
}

float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    Texture2D<float4> Source = ResourceDescriptorHeap[SourceIndex];
    const float4 Value = Source.Sample(PointClampSampler, Input.TexCoord);
    const float3 Picked = Channel == 0 ? Value.rgb : Value[Channel - 1].xxx;
    const float3 Scaled = saturate((Picked - Min) / max(Max - Min, 1.0e-6));

    // ImGui draws the texture without an sRGB conversion, and blends it with the alpha.
    return float4(EncodeSrgb(Scaled), 1.0);
}
