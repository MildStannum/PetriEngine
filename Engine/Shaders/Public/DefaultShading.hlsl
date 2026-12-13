#ifndef PE_DEFAULT_SHADING_HLSL
#define PE_DEFAULT_SHADING_HLSL

#include "Brdf.hlsl"
#include "Lights.hlsl"
#include "ShadingModel.hlsl"

// The parts of the default shading model, for shading models that add shadows or other ambient light to it. See
// Default.hlsl. All functions return the radiance to the camera in nit.
//
// From the bottom: a diffuse lobe under a GGX specular lobe, a clear coat, and fuzz. Each layer gets the light that the
// layers above do not reflect.

// What all lights share at a pixel.
struct PDefaultShading
{
    // The colors are from 0 to 1.
    PSurfaceData Surface;
    PShadingInput Input;

    // Of the specular lobe under the coat.
    float3 F0;
    float Roughness;
    float NoV;
    PSpecularEnergy Energy;

    // What the specular lobe leaves for the diffuse one.
    float3 DiffuseShare;

    // What the coat reflects of a light from everywhere, and what it leaves for the layers below.
    bool bCoat;
    float CoatAlbedo;
    float3 BaseScale;
    float3 EmissiveScale;

    // FuzzScale is what the fuzz leaves for the layers below.
    bool bFuzz;
    PFuzzLobe Fuzz;
    float FuzzScale;
};

PDefaultShading PrepareDefaultShading(PSurfaceData Surface, PShadingInput Input)
{
    // Parameters have no limits, but a layer cannot reflect more than all the light.
    Surface.DiffuseColor = saturate(Surface.DiffuseColor);
    Surface.F0 = saturate(Surface.F0);
    Surface.CoatColor = saturate(Surface.CoatColor);
    Surface.FuzzColor = saturate(Surface.FuzzColor);

    const float FuzzWeight = max(Surface.FuzzColor.r, max(Surface.FuzzColor.g, Surface.FuzzColor.b));
    PDefaultShading Shading;
    Shading.Surface = Surface;
    Shading.Input = Input;
    Shading.F0 = Surface.F0;
    Shading.Roughness = Surface.Roughness;
    Shading.bCoat = Surface.Coat > 0.0;
    Shading.CoatAlbedo = 0.0;
    Shading.BaseScale = 1.0;
    Shading.EmissiveScale = 1.0;
    Shading.bFuzz = FuzzWeight > 0.0;
    Shading.Fuzz = (PFuzzLobe)0;
    if (Shading.bCoat)
    {
        const float CoatNoV = saturate(dot(Input.CoatNormal, Input.ViewDirection));
        const float2 Dfg = GetDfg(Surface.CoatRoughness, CoatNoV);
        Shading.CoatAlbedo = PE_COAT_F0 * Dfg.x + Dfg.y;
        Shading.F0 = GetCoatedF0(Surface.F0, Surface.Coat);
        Shading.Roughness = GetCoatedRoughness(Surface.Roughness, Surface.Coat, Surface.CoatRoughness);
        Shading.BaseScale = lerp(1.0, Surface.CoatColor * (1.0 - Shading.CoatAlbedo), Surface.Coat);
        Shading.BaseScale *= GetCoatDarkening(
            Surface.DiffuseColor, Surface.F0, Shading.Roughness, Surface.Coat, CoatNoV);

        // The emission goes through the coat only once.
        Shading.EmissiveScale = lerp(1.0, sqrt(Surface.CoatColor) * (1.0 - Shading.CoatAlbedo), Surface.Coat);
    }
    if (Shading.bFuzz)
    {
        const float3 Normal = normalize(lerp(Input.Normal, Input.CoatNormal, Surface.Coat));
        Shading.Fuzz = GetFuzzLobe(Normal, Input.ViewDirection, Surface.FuzzRoughness);
    }
    Shading.FuzzScale = 1.0 - FuzzWeight * Shading.Fuzz.Albedo;
    Shading.NoV = saturate(dot(Input.Normal, Input.ViewDirection));
    Shading.Energy = GetSpecularEnergy(Shading.F0, Shading.Roughness, Shading.NoV);
    Shading.DiffuseShare = 1.0 - Shading.Energy.Albedo;
    return Shading;
}

float3 GetDefaultEmission(PDefaultShading Shading)
{
    return Shading.FuzzScale * Shading.EmissiveScale * Shading.Surface.Emissive;
}

// Multiply it by the part of the light that is not in shadow.
float3 ShadeDefaultLight(PDefaultShading Shading, PLightSample Light)
{
    const PSurfaceData Surface = Shading.Surface;
    const PShadingInput Input = Shading.Input;
    const float NoL = saturate(dot(Input.Normal, Light.Direction));
    const float VoL = dot(Input.ViewDirection, Light.Direction);
    const float3 Diffuse = DiffuseEon(Surface.DiffuseColor, Surface.Roughness, Shading.NoV, NoL, VoL);
    const float3 Specular = SpecularGgx(
        Shading.F0, Shading.Roughness, Input.Normal, Input.ViewDirection, Light.Direction);
    const float3 Base = Diffuse * Shading.DiffuseShare + Specular * Shading.Energy.Scale;
    float3 Reflected = NoL * Shading.BaseScale * Base;
    if (Shading.bCoat)
    {
        const float CoatNoL = saturate(dot(Input.CoatNormal, Light.Direction));
        const float3 Coat = SpecularGgx(
            PE_COAT_F0, Surface.CoatRoughness, Input.CoatNormal, Input.ViewDirection, Light.Direction);
        Reflected += CoatNoL * Surface.Coat * Coat;
    }
    if (Shading.bFuzz)
    {
        Reflected = Shading.FuzzScale * Reflected + Surface.FuzzColor * FuzzLtc(Shading.Fuzz, Light.Direction);
    }
    return Light.Illuminance * Reflected;
}

// The luminance of the environment as each lobe sees it, with the cosine and the shape of the lobe, divided by their
// sum. Diffuse is the irradiance around Input.Normal divided by pi, also for the fuzz, which is almost as wide.
// Specular is for Roughness around Input.Normal, and Coat for Surface.CoatRoughness around Input.CoatNormal.
float3 ShadeDefaultAmbient(PDefaultShading Shading, float3 Diffuse, float3 Specular, float3 Coat)
{
    const PSurfaceData Surface = Shading.Surface;
    const float3 Base = Diffuse * Surface.DiffuseColor * Shading.DiffuseShare + Specular * Shading.Energy.Albedo;
    const float3 UnderFuzz = Shading.BaseScale * Base + Coat * Surface.Coat * Shading.CoatAlbedo;
    const float3 Fuzz = Diffuse * Surface.FuzzColor * Shading.Fuzz.Albedo;
    return Surface.Occlusion * (Shading.FuzzScale * UnderFuzz + Fuzz);
}

// The same luminance from everywhere, such as Frame.AmbientColor.
float3 ShadeDefaultAmbient(PDefaultShading Shading, float3 Luminance)
{
    return ShadeDefaultAmbient(Shading, Luminance, Luminance, Luminance);
}

#endif
