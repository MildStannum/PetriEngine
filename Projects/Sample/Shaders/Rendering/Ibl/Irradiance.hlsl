#include "/Project/Shaders/Rendering/Ibl/IblSampling.hlsl"
#include "Bindings.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint EnvironmentIndex;
    uint TargetIndex;
};

static const uint SampleCount = 1024;

// The irradiance around each direction, divided by pi.
[numthreads(8, 8, 1)]
void ComputeMain(uint3 Texel : SV_DispatchThreadID)
{
    const TextureCube<float4> Environment = ResourceDescriptorHeap[EnvironmentIndex];
    RWTexture2DArray<float4> Target = ResourceDescriptorHeap[TargetIndex];
    float2 EnvironmentSize;
    Environment.GetDimensions(EnvironmentSize.x, EnvironmentSize.y);
    float3 Size;
    Target.GetDimensions(Size.x, Size.y, Size.z);

    const float3 Normal = GetCubeDirection(Texel, Size.x);
    float3 Sum = 0.0;
    for (uint Index = 0; Index < SampleCount; ++Index)
    {
        const float3 Local = SampleCosine(GetSamplePoint(Index, SampleCount));
        const float Mip = GetSampleMip(Local.z / PE_PI, SampleCount, EnvironmentSize.x);
        Sum += Environment.SampleLevel(LinearClampSampler, TurnToNormal(Local, Normal), Mip).rgb;
    }
    Target[Texel] = float4(Sum / SampleCount, 1.0);
}
