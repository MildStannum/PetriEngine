#include "Bindings.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;
    uint ResultIndex;
    uint Size;
};

// Writes the stored values of a picture as rows of RGBA8 pixels.
[numthreads(8, 8, 1)]
void ComputeMain(uint2 Pixel : SV_DispatchThreadID)
{
    Texture2D<float4> Source = ResourceDescriptorHeap[SourceIndex];
    RWByteAddressBuffer Result = ResourceDescriptorHeap[ResultIndex];
    const uint4 Bytes = uint4(round(saturate(Source[Pixel]) * 255.0));
    Result.Store((Pixel.y * Size + Pixel.x) * 4, Bytes.r | (Bytes.g << 8) | (Bytes.b << 16) | (Bytes.a << 24));
}
