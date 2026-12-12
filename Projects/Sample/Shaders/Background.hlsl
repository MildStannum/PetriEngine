#include "Fullscreen.hlsl"

static const float3 Color = float3(0.1, 0.2, 0.4);

float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    return float4(Color, 1.0);
}
