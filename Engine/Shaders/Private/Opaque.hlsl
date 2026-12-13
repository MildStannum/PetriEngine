#include "Bindings.hlsl"
#include "Lights.hlsl"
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

static const float Pi = 3.14159265;

float4 PixelMain(PVertexOutput Input) : SV_Target
{
    PSurfaceInput SurfaceInput;
    SurfaceInput.TexCoord = Input.TexCoord;
    SurfaceInput.Color = Input.Color;
    SurfaceInput.WorldPosition = Input.WorldPosition;
    SurfaceInput.WorldNormal = normalize(Input.WorldNormal);
    const PSurfaceData Surface = EvaluateSurface(SurfaceInput);

    // Only diffuse, until there are shading models.
    float3 Illuminance = 0.0;
    for (uint Index = 0; Index < GetLightCount(); ++Index)
    {
        const PLightSample Light = SampleLight(GetLight(Index), Input.WorldPosition);
        Illuminance += Light.Illuminance * saturate(dot(SurfaceInput.WorldNormal, Light.Direction));
    }
    const float3 Reflected = Surface.BaseColor * (Illuminance / Pi + Frame.AmbientColor * Surface.Occlusion);
    return float4((Reflected + Surface.Emissive) * View.Exposure, 1.0);
}

#endif
