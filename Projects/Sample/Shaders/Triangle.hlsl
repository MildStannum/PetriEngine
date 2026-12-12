#include "Bindings.hlsl"

struct PVertex
{
    float3 Position;
    float3 Color;
};

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint VertexBufferIndex;
    uint TextureIndex;
};

cbuffer PFrameConstants : register(PE_REGISTER_FRAME_CONSTANTS)
{
    float4x4 Transform;
};

struct PVertexOutput
{
    float4 Position : SV_Position;
    float3 Color : COLOR;
    float2 TexCoord : TEXCOORD;
};

PVertexOutput VertexMain(uint VertexId : SV_VertexID)
{
    StructuredBuffer<PVertex> Vertices = ResourceDescriptorHeap[VertexBufferIndex];
    const PVertex Vertex = Vertices[VertexId];

    PVertexOutput Output;
    Output.Position = mul(float4(Vertex.Position, 1.0), Transform);
    Output.Color = Vertex.Color;
    Output.TexCoord = Vertex.Position.xy * 4.0;
    return Output;
}

float4 PixelMain(PVertexOutput Input) : SV_Target
{
    Texture2D<float4> Checker = ResourceDescriptorHeap[TextureIndex];
    return float4(Input.Color, 1.0) * Checker.Sample(PointWrapSampler, Input.TexCoord);
}
