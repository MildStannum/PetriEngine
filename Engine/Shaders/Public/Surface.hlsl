#ifndef PE_SURFACE_HLSL
#define PE_SURFACE_HLSL

#include "Bindings.hlsl"
#include "ShaderParameters.hlsl"

// A surface file includes this file, declares its parameters, and defines
//
//     PSurfaceData EvaluateSurface(PSurfaceInput Input)
//
// The engine compiles it into the pixel shader of each pass that draws materials.

struct PSurfaceInput
{
    float2 TexCoord;

    // Of the vertex.
    float4 Color;
    float3 WorldPosition;

    // Of the vertex, normalized.
    float3 WorldNormal;
};

struct PSurfaceData
{
    float3 BaseColor;
    float Opacity;

    // In tangent space. +Z points out of the surface.
    float3 Normal;
    float Metallic;
    float Roughness;
    float Occlusion;
    float3 Emissive;
};

PSurfaceData MakeDefaultSurface()
{
    PSurfaceData Surface;
    Surface.BaseColor = 1.0;
    Surface.Opacity = 1.0;
    Surface.Normal = float3(0.0, 0.0, 1.0);
    Surface.Metallic = 0.0;
    Surface.Roughness = 0.5;
    Surface.Occlusion = 1.0;
    Surface.Emissive = 0.0;
    return Surface;
}

#endif
