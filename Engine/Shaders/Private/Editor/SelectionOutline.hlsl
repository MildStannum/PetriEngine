#include "Bindings.hlsl"
#include "Fullscreen.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint MaskIndex;
};

// Around the mask, not over it. The alpha blends it with the picture.
float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    const int Radius = 2;
    const float3 Color = float3(1.0, 0.35, 0.02);

    Texture2D<float> Mask = ResourceDescriptorHeap[MaskIndex];
    const int2 Pixel = int2(Input.Position.xy);
    if (Mask[Pixel] > 0.5)
    {
        discard;
    }

    float Distance = Radius + 1.0;
    for (int Y = -Radius; Y <= Radius; ++Y)
    {
        for (int X = -Radius; X <= Radius; ++X)
        {
            // Pixels outside of the texture are 0.
            if (Mask[Pixel + int2(X, Y)] > 0.5)
            {
                Distance = min(Distance, length(float2(X, Y)));
            }
        }
    }
    return float4(Color, saturate(Radius + 0.5 - Distance));
}
