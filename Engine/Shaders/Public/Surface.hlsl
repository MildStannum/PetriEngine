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

    // Of the vertex, normalized. On the back faces of two-sided materials it is turned around.
    float3 WorldNormal;
};

// SetMetallicRoughness() and SetSpecularGlossiness() fill the colors and the roughness.
struct PSurfaceData
{
    // The albedo of the diffuse lobe.
    float3 DiffuseColor;

    // How much translucent materials cover. Masked materials have no pixels where it is below their cutoff.
    float Opacity;

    // The specular reflectance at normal incidence.
    float3 F0;
    float Roughness;

    // In tangent space. +Z points out of the surface.
    float3 Normal;
    float Occlusion;

    // In nit.
    float3 Emissive;

    // How much of a clear coat lies over the layers above. 0 is no coat.
    float Coat;

    // What is left of the light after it goes through the coat and back.
    float3 CoatColor;
    float CoatRoughness;

    // In tangent space. The coat does not follow Normal.
    float3 CoatNormal;

    // The fibers over everything else. Black is no fuzz.
    float3 FuzzColor;
    float FuzzRoughness;

    // For the shading models of projects. The engine does not read them.
    float4 CustomData0;
    float4 CustomData1;
};

PSurfaceData MakeDefaultSurface()
{
    PSurfaceData Surface;
    Surface.DiffuseColor = 1.0;
    Surface.Opacity = 1.0;
    Surface.F0 = 0.04;
    Surface.Roughness = 0.5;
    Surface.Normal = float3(0.0, 0.0, 1.0);
    Surface.Occlusion = 1.0;
    Surface.Emissive = 0.0;
    Surface.Coat = 0.0;
    Surface.CoatColor = 1.0;
    Surface.CoatRoughness = 0.0;
    Surface.CoatNormal = float3(0.0, 0.0, 1.0);
    Surface.FuzzColor = 0.0;
    Surface.FuzzRoughness = 0.5;
    Surface.CustomData0 = 0.0;
    Surface.CustomData1 = 0.0;
    return Surface;
}

void SetMetallicRoughness(inout PSurfaceData Surface, float3 BaseColor, float Metallic, float Roughness)
{
    Surface.DiffuseColor = BaseColor * (1.0 - Metallic);
    Surface.F0 = lerp(0.04, BaseColor, Metallic);
    Surface.Roughness = Roughness;
}

// As in KHR_materials_pbrSpecularGlossiness of glTF.
void SetSpecularGlossiness(inout PSurfaceData Surface, float3 Diffuse, float3 Specular, float Glossiness)
{
    Surface.DiffuseColor = Diffuse * (1.0 - max(Specular.r, max(Specular.g, Specular.b)));
    Surface.F0 = Specular;
    Surface.Roughness = 1.0 - Glossiness;
}

// For parameters declared with PE_PARAMETER_TEXTURE. Uses AnisotropicWrapSampler.
float4 SampleTexture(uint Texture, float2 TexCoord)
{
    const Texture2D<float4> Resource = ResourceDescriptorHeap[Texture];
    return Resource.Sample(AnisotropicWrapSampler, TexCoord);
}

// In tangent space. Only reads red and green, because compressed normal maps have no blue.
float3 SampleNormalMap(uint Texture, float2 TexCoord)
{
    const float2 Normal = SampleTexture(Texture, TexCoord).rg * 2.0 - 1.0;

    // Above zero, so that a surface can scale red and green by zero and normalize.
    return float3(Normal, sqrt(max(1.0 - dot(Normal, Normal), 1e-4)));
}

#endif
