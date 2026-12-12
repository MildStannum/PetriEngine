#include "Bindings.hlsl"
#include "Fullscreen.hlsl"
#include "ShaderParameters.hlsl"

// The engine finds the values by the names of the variables. See Grain.ppass.
cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SceneColorIndex;
    float Time;
    uint ParameterIndex;
};

PE_PARAMETERS_BEGIN(PGrainParameters)
    // How much the brightness changes.
    PE_PARAMETER_RANGE(float, Intensity, 0.15, 0.0, 1.0)
PE_PARAMETERS_END(PGrainParameters, Parameters);

static const float FramesPerSecond = 24.0;

// PCG hash, from 0 to 1.
float Random(uint3 Seed)
{
    Seed = Seed * 1664525u + 1013904223u;
    Seed.x += Seed.y * Seed.z;
    Seed.y += Seed.z * Seed.x;
    Seed.z += Seed.x * Seed.y;
    Seed ^= Seed >> 16u;
    Seed.x += Seed.y * Seed.z;
    return float(Seed.x >> 8u) / 16777215.0;
}

float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    Texture2D<float4> SceneColor = ResourceDescriptorHeap[SceneColorIndex];
    const uint2 Pixel = uint2(Input.Position.xy);
    float4 Color = SceneColor.Load(int3(Pixel, 0));
    const float Grain = Random(uint3(Pixel, uint(Time * FramesPerSecond))) - 0.5;
    Color.rgb *= 1.0 + Parameters.Intensity * Grain;
    return Color;
}
