#ifndef IBL_SAMPLING_HLSL
#define IBL_SAMPLING_HLSL

#include "Brdf.hlsl"

// What the shaders that bake the cubes of PIbl share.

// The world direction through the middle of a texel. Z is the face, in the order of the faces of a cube texture.
float3 GetCubeDirection(uint3 Texel, float FaceSize)
{
    const float2 Position = (Texel.xy + 0.5) / FaceSize * 2.0 - 1.0;
    const float U = Position.x;
    const float V = Position.y;
    const float3 Directions[6] = {
        float3(1.0, -V, -U),
        float3(-1.0, -V, U),
        float3(U, 1.0, V),
        float3(U, -1.0, -V),
        float3(U, -V, 1.0),
        float3(-U, -V, -1.0),
    };
    return normalize(Directions[Texel.z]);
}

// Points that cover the unit square evenly (Hammersley): the index over the count, and the bits of the index mirrored
// at the binary point.
float2 GetSamplePoint(uint Index, uint Count)
{
    return float2((Index + 0.5) / Count, reversebits(Index) / 4294967296.0);
}

// From a space where Normal is +Z.
float3 TurnToNormal(float3 Local, float3 Normal)
{
    const float3 Axis = abs(Normal.z) < 0.9 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
    const float3 Tangent = normalize(cross(Axis, Normal));
    const float3 Bitangent = cross(Normal, Tangent);
    return Local.x * Tangent + Local.y * Bitangent + Local.z * Normal;
}

// In a space where the normal is +Z. The density is cos / pi.
float3 SampleCosine(float2 Point)
{
    const float Angle = 2.0 * PE_PI * Point.y;
    const float Radius = sqrt(Point.x);
    return float3(Radius * cos(Angle), Radius * sin(Angle), sqrt(1.0 - Point.x));
}

// A half vector in a space where the normal is +Z. The density is DistributionGgx() * cos. Walter et al. 2007,
// "Microfacet Models for Refraction through Rough Surfaces".
float3 SampleGgx(float2 Point, float Alpha)
{
    const float Angle = 2.0 * PE_PI * Point.y;
    const float SquaredCosine = (1.0 - Point.x) / (1.0 + (Alpha * Alpha - 1.0) * Point.x);
    const float Sine = sqrt(saturate(1.0 - SquaredCosine));
    return float3(Sine * cos(Angle), Sine * sin(Angle), sqrt(SquaredCosine));
}

// The mip where one texel is about as large as what one of Count samples stands for, and one more, so that samples
// overlap. Colbert and Krivanek, "GPU-Based Importance Sampling", GPU Gems 3, 2007. Density is per solid angle.
float GetSampleMip(float Density, uint Count, float FaceSize)
{
    const float SampleAngle = 1.0 / (Count * max(Density, 1e-6));
    const float TexelAngle = 4.0 * PE_PI / (6.0 * FaceSize * FaceSize);
    return max(0.5 * log2(SampleAngle / TexelAngle) + 1.0, 0.0);
}

#endif
