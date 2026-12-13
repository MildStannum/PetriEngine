#include "Bindings.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;
    uint ResultIndex;
    uint2 Pixel;
};

[numthreads(1, 1, 1)]
void ComputeMain()
{
    Texture2D<uint> Source = ResourceDescriptorHeap[SourceIndex];
    RWByteAddressBuffer Result = ResourceDescriptorHeap[ResultIndex];
    Result.Store(0, Source[Pixel]);
}
