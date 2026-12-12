#include "Bindings.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;
};

struct PVertexOutput
{
    float4 Position : SV_Position;
    float2 TexCoord : TEXCOORD;
};

// One triangle that covers the whole screen.
PVertexOutput VertexMain(uint VertexId : SV_VertexID)
{
    PVertexOutput Output;
    Output.TexCoord = float2((VertexId << 1) & 2, VertexId & 2);
    Output.Position = float4(Output.TexCoord * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return Output;
}

float4 PixelMain(PVertexOutput Input) : SV_Target
{
    Texture2D<float4> Source = ResourceDescriptorHeap[SourceIndex];
    return Source.Sample(LinearClampSampler, Input.TexCoord);
}
