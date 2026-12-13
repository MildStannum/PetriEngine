#ifndef PE_BRDF_HLSL
#define PE_BRDF_HLSL

#include "FrameConstants.hlsl"

// Reflection functions for shading models. All directions are normalized and point away from the surface.
// Roughness is the one of PSurfaceData, and Alpha is its square.

#define PE_PI 3.14159265

// Smaller values make highlights of point lights that are smaller than a pixel and flicker.
#define PE_MIN_ROUGHNESS 0.045

float3 DiffuseLambert(float3 DiffuseColor)
{
    return DiffuseColor / PE_PI;
}

// The energy-preserving Oren-Nayar model with the approximations that Unreal Engine makes. Portsmouth, Kutz and Hill,
// "EON: A Practical Energy-Preserving Rough Diffuse BRDF", 2025. VoL is from -1 to 1.
float3 DiffuseEon(float3 DiffuseColor, float Roughness, float NoV, float NoL, float VoL)
{
    // Roughness is for the specular lobe, and the full range would be too rough here.
    const float DiffuseRoughness = 0.4 * Roughness;

    // Keeps the color close to the one of Lambert, because the light of many bounces is more saturated.
    const float3 Albedo = DiffuseColor * (1.0 + 0.189468 * (1.0 - DiffuseColor) * DiffuseRoughness);

    // The falloff is close to 1 / (1 + Constant * DiffuseRoughness).
    const float Constant = 0.5 - 2.0 / (3.0 * PE_PI);
    const float Falloff = 1.0 - DiffuseRoughness * Constant / (1.0 + Constant);
    const float Difference = VoL - NoV * NoL;
    const float Facing = Difference > 0.0 ? Difference / max(max(NoV, NoL), 1e-4) : Difference;
    const float SingleBounce = Falloff * (1.0 + DiffuseRoughness * Facing);

    // What one bounce does not return to the view direction.
    const float ManyBounces = 1.0 - Falloff * (1.0 + 0.262048 * DiffuseRoughness * (1.0 - NoV));
    return Albedo / PE_PI * (SingleBounce + Albedo * ManyBounces);
}

float DistributionGgx(float Alpha, float NoH)
{
    const float SquaredAlpha = Alpha * Alpha;
    const float Denominator = (NoH * SquaredAlpha - NoH) * NoH + 1.0;
    return SquaredAlpha / (PE_PI * Denominator * Denominator);
}

// The height-correlated masking and shadowing of Smith, divided by 4 * NoL * NoV. NoV must be above 0.
float VisibilitySmithGgx(float Alpha, float NoL, float NoV)
{
    const float SquaredAlpha = Alpha * Alpha;
    const float ViewTerm = NoL * sqrt(NoV * NoV * (1.0 - SquaredAlpha) + SquaredAlpha);
    const float LightTerm = NoV * sqrt(NoL * NoL * (1.0 - SquaredAlpha) + SquaredAlpha);
    return 0.5 / (ViewTerm + LightTerm);
}

float3 FresnelSchlick(float3 F0, float VoH)
{
    return F0 + (1.0 - F0) * pow(1.0 - VoH, 5.0);
}

// Only the light that leaves after one bounce. GetSpecularEnergy() has the scale for the rest.
float3 SpecularGgx(float3 F0, float Roughness, float3 Normal, float3 ViewDirection, float3 LightDirection)
{
    const float Alpha = pow(max(Roughness, PE_MIN_ROUGHNESS), 2.0);
    const float3 Sum = ViewDirection + LightDirection;

    // 0 if the light is right behind the surface.
    const float3 HalfVector = Sum / sqrt(max(dot(Sum, Sum), 1e-8));
    const float NoL = saturate(dot(Normal, LightDirection));
    const float NoV = max(dot(Normal, ViewDirection), 1e-4);
    const float NoH = saturate(dot(Normal, HalfVector));
    const float VoH = saturate(dot(ViewDirection, HalfVector));
    return DistributionGgx(Alpha, NoH) * VisibilitySmithGgx(Alpha, NoL, NoV) * FresnelSchlick(F0, VoH);
}

// What the specular lobe reflects of a light from everywhere, for one view direction.
struct PSpecularEnergy
{
    // Multiply SpecularGgx() by it. It adds the light that leaves after more than one bounce.
    float3 Scale;

    // The share that is reflected, with Scale. The layer below gets the rest.
    float3 Albedo;
};

// Turquin, "Practical multiple scattering compensation for microfacet models", 2019.
PSpecularEnergy GetSpecularEnergy(float3 F0, float Roughness, float NoV)
{
    const Texture2D<float2> Table = ResourceDescriptorHeap[Frame.DfgTable];
    const float2 TexCoord = float2(NoV, max(Roughness, PE_MIN_ROUGHNESS));
    const float2 Dfg = Table.SampleLevel(LinearClampSampler, TexCoord, 0.0);

    // Without Fresnel, all the light that is missing has bounced more than once.
    const float SingleBounce = max(Dfg.x + Dfg.y, 1e-4);
    PSpecularEnergy Energy;
    Energy.Scale = 1.0 + F0 * (1.0 - SingleBounce) / SingleBounce;
    Energy.Albedo = (F0 * Dfg.x + Dfg.y) * Energy.Scale;
    return Energy;
}

#endif
