#ifndef PE_BRDF_HLSL
#define PE_BRDF_HLSL

#include "FrameConstants.hlsl"

// Reflection functions for shading models. All directions are normalized and point away from the surface.
// Roughness is the one of PSurfaceData, and Alpha is its square.

#define PE_PI 3.14159265

// Smaller values make highlights of point lights that are smaller than a pixel and flicker.
#define PE_MIN_ROUGHNESS 0.045

// The specular reflectance of a clear coat at normal incidence, for an index of refraction of 1.5.
#define PE_COAT_F0 0.04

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

// The scale of F0 and the part to add, for the light that a GGX lobe reflects after one bounce.
float2 GetDfg(float Roughness, float NoV)
{
    const Texture2D<float2> Table = ResourceDescriptorHeap[Frame.DfgTable];
    return Table.SampleLevel(LinearClampSampler, float2(NoV, max(Roughness, PE_MIN_ROUGHNESS)), 0.0);
}

// Turquin, "Practical multiple scattering compensation for microfacet models", 2019.
PSpecularEnergy GetSpecularEnergy(float3 F0, float Roughness, float NoV)
{
    const float2 Dfg = GetDfg(Roughness, NoV);

    // Without Fresnel, all the light that is missing has bounced more than once.
    const float SingleBounce = max(Dfg.x + Dfg.y, 1e-4);
    PSpecularEnergy Energy;
    Energy.Scale = 1.0 + F0 * (1.0 - SingleBounce) / SingleBounce;
    Energy.Albedo = (F0 * Dfg.x + Dfg.y) * Energy.Scale;
    return Energy;
}

// The functions for the coat follow the OpenPBR Surface specification 1.1.2. Its base has an index of refraction and a
// metalness, and here both are in F0.

// The F0 of the base under a coat, where the light comes from the coat and not from air.
float3 GetCoatedF0(float3 F0, float Coat)
{
    const float3 Root = min(sqrt(F0), 0.999);
    const float3 Ior = (1.0 + Root) / (1.0 - Root);
    const float3 Ratio = Ior / 1.5;
    const float3 CoatedIor = lerp(Ior, max(Ratio, 1.0 / Ratio), Coat);
    const float3 CoatedRoot = (CoatedIor - 1.0) / (CoatedIor + 1.0);
    return CoatedRoot * CoatedRoot;
}

// The roughness of the base under a coat that blurs the light on its way in and out.
float GetCoatedRoughness(float Roughness, float Coat, float CoatRoughness)
{
    const float Sum = pow(Roughness, 4.0) + 2.0 * pow(CoatRoughness, 4.0);
    return lerp(Roughness, pow(min(Sum, 1.0), 0.25), Coat);
}

// The scale of the light from the base for what the coat reflects back to it, which the base absorbs again. Takes the
// F0 without the coat and the roughness with it.
float3 GetCoatDarkening(float3 DiffuseColor, float3 F0, float CoatedRoughness, float Coat, float CoatNoV)
{
    // What the coat reflects back inside: for a smooth base, and for a rough one 1 - (1 - 0.0918) / 1.5^2, where 0.0918
    // is the Fresnel reflectance of light from everywhere. Both are below 1, which would divide zero by zero over a base
    // that reflects everything.
    const float SmoothReflectance = FresnelSchlick(PE_COAT_F0, max(CoatNoV, 1e-4)).x;
    const float RoughReflectance = 0.596;
    const float BaseRoughness = lerp(1.0, CoatedRoughness, saturate(max(F0.r, max(F0.g, F0.b))));
    const float Reflectance = lerp(SmoothReflectance, RoughReflectance, BaseRoughness);
    const float3 BaseAlbedo = lerp(DiffuseColor, 1.0, F0);
    return lerp(1.0, (1.0 - Reflectance) / (1.0 - BaseAlbedo * Reflectance), Coat);
}

// A layer of fibers for one view direction. Zeltner, Burley and Chiang, "Practical Multiple-Scattering Sheen Using
// Linearly Transformed Cosines", 2022, with the fits of MaterialX (mx_microfacet_sheen.glsl) instead of tables.
struct PFuzzLobe
{
    float3 Normal;

    // Perpendicular to the normal, on the side of the view direction.
    float3 Tangent;

    // The share of the light that the fibers reflect.
    float Albedo;

    // Of the matrix that turns the lobe into a cosine.
    float InverseA;
    float InverseB;
};

PFuzzLobe GetFuzzLobe(float3 Normal, float3 ViewDirection, float Roughness)
{
    const float SignedNoV = dot(Normal, ViewDirection);
    const float X = clamp(SignedNoV, 1e-4, 1.0);
    const float Y = clamp(Roughness, 0.01, 1.0);

    // Any perpendicular vector if the view direction is the normal.
    const float3 Axis = abs(Normal.z) < 0.9 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
    const float3 Projected = ViewDirection - Normal * SignedNoV;

    const float Width = Y * (0.0206607 + 1.58491 * Y) / (0.0379424 + Y * (1.32227 + Y));
    const float Center = Y * (-0.193854 + Y * (-1.14885 + Y * (1.7932 - 0.95943 * Y * Y))) / (0.046391 + Y);
    const float Offset = Y * (0.000654023 + Y * (-0.0207818 + 0.119681 * Y)) / (1.26264 + Y * (-1.92021 + Y));
    const float Distance = (X - Center) / Width;

    PFuzzLobe Lobe;
    Lobe.Normal = Normal;
    Lobe.Tangent = normalize(dot(Projected, Projected) > 1e-8 ? Projected : cross(Normal, Axis));
    Lobe.Albedo = saturate(exp(-0.5 * Distance * Distance) / (Width * sqrt(2.0 * PE_PI)) + Offset);
    Lobe.InverseA = Y * (2.58126 * X + 0.813703 * Y) / (1.0 + 0.310327 * X * X + 2.60994 * X * Y);
    Lobe.InverseB = sqrt(1.0 - X) * (Y - 1.0) * Y * Y * Y /
        (0.0000254053 + 1.71228 * X - 1.71506 * X * Y + 1.34174 * Y * Y);
    return Lobe;
}

// Has the cosine of the light direction in it, so do not multiply it by NoL.
float FuzzLtc(PFuzzLobe Lobe, float3 LightDirection)
{
    const float3 Bitangent = cross(Lobe.Normal, Lobe.Tangent);
    const float3 Local = float3(
        dot(LightDirection, Lobe.Tangent), dot(LightDirection, Bitangent), dot(LightDirection, Lobe.Normal));
    const float3 Cosine = float3(
        Lobe.InverseA * Local.x + Lobe.InverseB * Local.z, Lobe.InverseA * Local.y, Local.z);
    const float Jacobian = Lobe.InverseA / dot(Cosine, Cosine);
    return Lobe.Albedo * max(Cosine.z, 0.0) / PE_PI * Jacobian * Jacobian;
}

#endif
