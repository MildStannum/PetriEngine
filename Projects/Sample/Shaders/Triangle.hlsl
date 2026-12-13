#include "Bindings.hlsl"
#include "MeshVertex.hlsl"
#include "ViewConstants.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint TextureIndex;
};

// Replaces the constants of the engine in this pass.
cbuffer PObjectConstants : register(PE_REGISTER_FRAME_CONSTANTS)
{
    float4x4 ObjectToWorld;
};

struct PVertexOutput
{
    float4 Position : SV_Position;
    float3 Color : COLOR;
    float2 TexCoord : TEXCOORD;
};

PVertexOutput VertexMain(PMeshVertex Vertex)
{
    PVertexOutput Output;
    Output.Position = mul(mul(float4(Vertex.Position, 1.0), ObjectToWorld), View.WorldToClip);
    Output.Color = Vertex.Color.rgb;
    Output.TexCoord = Vertex.TexCoord;
    return Output;
}

float4 PixelMain(PVertexOutput Input) : SV_Target
{
    Texture2D<float4> Checker = ResourceDescriptorHeap[TextureIndex];
    return float4(Input.Color, 1.0) * Checker.Sample(LinearWrapSampler, Input.TexCoord);
}
