#include "Fullscreen.hlsl"
#include "Lights.hlsl"
#include "ViewConstants.hlsl"

// In pixels.
static const float Size = 24.0;
static const float Margin = 12.0;

static const float Pi = 3.14159265;

// Fills a square in the lower right corner with the light that a white surface reflects when it faces the first
// directional light. Shows that a pass of a project can read the lights.
float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    const float2 FromCorner = View.ViewSize - Input.Position.xy - Margin;
    if (any(FromCorner < 0.0) || any(FromCorner > Size) || Frame.DirectionalLightCount == 0)
    {
        discard;
    }
    return float4(GetLight(0).Color / Pi * View.Exposure, 1.0);
}
