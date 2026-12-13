#include "/Project/Shaders/Rendering/Ibl/IblSampling.hlsl"
#include "Bindings.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint EnvironmentIndex;

    // A view of one mip.
    uint TargetIndex;
    float Roughness;
};

static const uint SampleCount = 1024;

// The environment as a GGX lobe around each direction sees it. The lobe depends on the view direction too, but the cube
// has no place for it, so the surface is seen from straight above. Karis, "Real Shading in Unreal Engine 4", 2013.
[numthreads(8, 8, 1)]
void ComputeMain(uint3 Texel : SV_DispatchThreadID)
{
    const TextureCube<float4> Environment = ResourceDescriptorHeap[EnvironmentIndex];
    RWTexture2DArray<float4> Target = ResourceDescriptorHeap[TargetIndex];
    float2 EnvironmentSize;
    Environment.GetDimensions(EnvironmentSize.x, EnvironmentSize.y);
    uint3 Size;
    Target.GetDimensions(Size.x, Size.y, Size.z);
    if (any(Texel.xy >= Size.xy))
    {
        return;
    }

    const float3 Normal = GetCubeDirection(Texel, Size.x);
    if (Roughness == 0.0)
    {
        const float Mip = max(log2(EnvironmentSize.x / Size.x), 0.0);
        Target[Texel] = float4(Environment.SampleLevel(LinearClampSampler, Normal, Mip).rgb, 1.0);
        return;
    }

    const float Alpha = Roughness * Roughness;
    float3 Sum = 0.0;
    float WeightSum = 0.0;
    for (uint Index = 0; Index < SampleCount; ++Index)
    {
        // The view direction is the normal, +Z here.
        const float3 HalfVector = SampleGgx(GetSamplePoint(Index, SampleCount), Alpha);
        const float3 Light = 2.0 * HalfVector.z * HalfVector - float3(0.0, 0.0, 1.0);
        if (Light.z <= 0.0)
        {
            continue;
        }

        // The density of the half vector divided by 4 * VoH, where VoH and the cosine are the same.
        const float Density = DistributionGgx(Alpha, HalfVector.z) * 0.25;
        const float Mip = GetSampleMip(Density, SampleCount, EnvironmentSize.x);
        const float3 Color = Environment.SampleLevel(LinearClampSampler, TurnToNormal(Light, Normal), Mip).rgb;
        Sum += Light.z * Color;
        WeightSum += Light.z;
    }
    Target[Texel] = float4(Sum / WeightSum, 1.0);
}
