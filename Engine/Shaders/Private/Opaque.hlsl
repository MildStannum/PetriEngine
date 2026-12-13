#include "Bindings.hlsl"
#include "MeshVertex.hlsl"
#include "ObjectData.hlsl"
#include "ViewConstants.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint ObjectBufferIndex;
    uint ObjectIndex;

    // Of the material.
    uint ParameterIndex;
};

struct PVertexOutput
{
    float4 Position : SV_Position;
    float3 WorldPosition : POSITION;
    float3 WorldNormal : NORMAL;
    float2 TexCoord : TEXCOORD0;
    float4 Color : COLOR0;
};

PVertexOutput VertexMain(PMeshVertex Vertex)
{
    const PObjectData Object = LoadObjectData(ObjectBufferIndex, ObjectIndex);
    const float4 WorldPosition = mul(float4(Vertex.Position, 1.0), Object.ObjectToWorld);

    PVertexOutput Output;
    Output.Position = mul(WorldPosition, View.WorldToClip);
    Output.WorldPosition = WorldPosition.xyz;
    Output.WorldNormal = mul(Vertex.Normal, (float3x3)Object.NormalToWorld);
    Output.TexCoord = Vertex.TexCoord;
    Output.Color = Vertex.Color;
    return Output;
}

// The renderer defines it for the pixel shader of each surface.
#if defined(PE_SURFACE_FILE)

#include PE_SURFACE_FILE

float4 PixelMain(PVertexOutput Input) : SV_Target
{
    PSurfaceInput SurfaceInput;
    SurfaceInput.TexCoord = Input.TexCoord;
    SurfaceInput.Color = Input.Color;
    SurfaceInput.WorldPosition = Input.WorldPosition;
    SurfaceInput.WorldNormal = normalize(Input.WorldNormal);
    const PSurfaceData Surface = EvaluateSurface(SurfaceInput);

    // Brighter where the surface faces up, so that shapes can be told apart before there is lighting.
    const float Shade = lerp(0.35, 1.0, SurfaceInput.WorldNormal.z * 0.5 + 0.5);
    return float4(Surface.BaseColor * Shade + Surface.Emissive, 1.0);
}

#endif
