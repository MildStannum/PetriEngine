#include "Bindings.hlsl"
#include "MeshVertex.hlsl"
#include "ObjectData.hlsl"
#include "ViewConstants.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint ObjectBufferIndex;
    uint ObjectIndex;
};

struct PVertexOutput
{
    float4 Position : SV_Position;
    float3 Normal : NORMAL;
    float3 Color : COLOR;
};

PVertexOutput VertexMain(PMeshVertex Vertex)
{
    const PObjectData Object = LoadObjectData(ObjectBufferIndex, ObjectIndex);

    PVertexOutput Output;
    Output.Position = mul(mul(float4(Vertex.Position, 1.0), Object.ObjectToWorld), View.WorldToClip);
    Output.Normal = mul(Vertex.Normal, (float3x3)Object.NormalToWorld);
    Output.Color = Vertex.Color.rgb;
    return Output;
}

// Shows the normal in world space.
float4 PixelMain(PVertexOutput Input) : SV_Target
{
    return float4((normalize(Input.Normal) * 0.5 + 0.5) * Input.Color, 1.0);
}
