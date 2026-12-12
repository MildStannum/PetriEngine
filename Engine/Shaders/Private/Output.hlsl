#include "Bindings.hlsl"
#include "Fullscreen.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;
};

float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    Texture2D<float4> Source = ResourceDescriptorHeap[SourceIndex];
    return Source.Sample(LinearClampSampler, Input.TexCoord);
}
