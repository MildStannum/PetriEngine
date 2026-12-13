#include "/Project/Shaders/Rendering/Ibl/IblRotation.hlsl"
#include "Bindings.hlsl"
#include "Fullscreen.hlsl"
#include "ViewConstants.hlsl"

// Matches PSkyConstants in Ibl.cpp.
cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint EnvironmentIndex;

    // In nit.
    float Intensity;
    float2 Rotation;
};

float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    // On the near plane, where depth is 1.
    const float2 Clip = Input.TexCoord * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float4 Position = mul(float4(Clip, 1.0, 1.0), View.ClipToWorld);
    const float3 Direction = RotateToEnvironment(Position.xyz / Position.w - View.CameraPosition, Rotation);
    const TextureCube<float4> Environment = ResourceDescriptorHeap[EnvironmentIndex];
    const float3 Color = Environment.SampleLevel(LinearClampSampler, Direction, 0.0).rgb;
    return float4(min(Color * Intensity * View.Exposure, 65504.0), 1.0);
}
