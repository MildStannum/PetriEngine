#ifndef SAMPLE_PASS_CONSTANTS_HLSL
#define SAMPLE_PASS_CONSTANTS_HLSL

#include "/Project/Shaders/Rendering/Ibl/IblRotation.hlsl"
#include "Bindings.hlsl"

// Matches PSamplePassConstants in SamplePassConstants.h.
struct PSamplePassConstants
{
    float4x4 WorldToShadow;
    uint ShadowMapIndex;
    uint ShadowLightIndex;
    float ShadowNormalOffset;
    float ShadowTexelSize;
    uint IblIrradianceIndex;
    uint IblPrefilteredIndex;
    float IblIntensity;
    float IblLastMip;
    float2 IblRotation;
    float2 Padding;
};

ConstantBuffer<PSamplePassConstants> SamplePass : register(PE_REGISTER_PASS_CONSTANTS);

// The part of the light that reaches the position, from 0 to 1. 1 for lights without a shadow map and outside the map.
float GetShadowVisibility(uint LightIndex, float3 WorldPosition, float3 GeometricNormal)
{
    if (SamplePass.ShadowMapIndex == 0xFFFFFFFF || LightIndex != SamplePass.ShadowLightIndex)
    {
        return 1.0;
    }
    const float3 Position = WorldPosition + GeometricNormal * SamplePass.ShadowNormalOffset;
    const float3 Clip = mul(float4(Position, 1.0), SamplePass.WorldToShadow).xyz;
    if (any(abs(Clip.xy) > 1.0) || Clip.z < 0.0 || Clip.z > 1.0)
    {
        return 1.0;
    }

    const Texture2D<float> ShadowMap = ResourceDescriptorHeap[SamplePass.ShadowMapIndex];
    const float2 TexCoord = Clip.xy * float2(0.5, -0.5) + 0.5;
    float Sum = 0.0;
    for (int Y = -1; Y <= 1; ++Y)
    {
        for (int X = -1; X <= 1; ++X)
        {
            const float2 Offset = float2(X, Y) * SamplePass.ShadowTexelSize;
            Sum += ShadowMap.SampleCmpLevelZero(ShadowSampler, TexCoord + Offset, Clip.z);
        }
    }
    return Sum / 9.0;
}

// The light of the environment around the normal in nit, as ShadeDefaultAmbient() takes it. Black without PIbl.
float3 SampleIblDiffuse(float3 Normal)
{
    if (SamplePass.IblIrradianceIndex == 0xFFFFFFFF)
    {
        return 0.0;
    }
    const TextureCube<float4> Irradiance = ResourceDescriptorHeap[SamplePass.IblIrradianceIndex];
    const float3 Direction = RotateToEnvironment(Normal, SamplePass.IblRotation);
    return Irradiance.SampleLevel(LinearClampSampler, Direction, 0.0).rgb * SamplePass.IblIntensity;
}

// The same for a specular lobe.
float3 SampleIblSpecular(float3 Normal, float3 ViewDirection, float Roughness)
{
    if (SamplePass.IblPrefilteredIndex == 0xFFFFFFFF)
    {
        return 0.0;
    }
    const TextureCube<float4> Prefiltered = ResourceDescriptorHeap[SamplePass.IblPrefilteredIndex];
    const float3 Direction = RotateToEnvironment(reflect(-ViewDirection, Normal), SamplePass.IblRotation);
    const float Mip = saturate(Roughness) * SamplePass.IblLastMip;
    return Prefiltered.SampleLevel(LinearClampSampler, Direction, Mip).rgb * SamplePass.IblIntensity;
}

#endif
