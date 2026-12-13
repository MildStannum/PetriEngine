#ifndef PE_BRDF_HLSL
#define PE_BRDF_HLSL

// Reflection functions for shading models. All directions are normalized and point away from the surface.
// Roughness is the one of PSurfaceData, and Alpha is its square.

#define PE_PI 3.14159265

// Smaller values make highlights of point lights that are smaller than a pixel and flicker.
#define PE_MIN_ROUGHNESS 0.045

float3 DiffuseLambert(float3 DiffuseColor)
{
    return DiffuseColor / PE_PI;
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

// The share of a light from everywhere that the specular lobe reflects, approximately.
// EnvBRDFApprox() of Karis, "Physically Based Shading on Mobile", 2014.
float3 AmbientSpecularGgx(float3 F0, float Roughness, float NoV)
{
    const float4 C0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 C1 = float4(1.0, 0.0425, 1.04, -0.04);
    const float4 R = Roughness * C0 + C1;
    const float A004 = min(R.x * R.x, exp2(-9.28 * NoV)) * R.x + R.y;
    const float2 ScaleAndBias = float2(-1.04, 1.04) * A004 + R.zw;
    return F0 * ScaleAndBias.x + ScaleAndBias.y;
}

#endif
