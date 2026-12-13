#include "Bindings.hlsl"
#include "Fullscreen.hlsl"

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint SourceIndex;
};

// AgX by Troy Sobotka, with the matrices and the curve of "AgX Base" in Blender by Eary Chow. Blender also mixes back
// some of the hue from before the curve, which this does not do. The input and the output are linear Rec. 709.
float3 ToneMap(float3 Color)
{
    // To Rec. 2020, with the primaries moved inwards so that bright colors turn white.
    const float3x3 ToAgx = float3x3(
        0.544814746488245, 0.140416948464053, 0.0888104196149096,
        0.373787398372697, 0.754137554567394, 0.178871756420858,
        0.0813978551390581, 0.105445496968552, 0.732317823964232);
    const float3x3 FromAgx = float3x3(
        1.96488741169489, -0.299313364904742, -0.164352742528393,
        -0.855988495690215, 1.32639796461980, -0.238183969428088,
        -0.108898916004672, -0.0270845997150571, 1.40253671195648);

    // The range of the curve, in log2 of the color.
    const float MinExposure = -12.47393;
    const float MaxExposure = 4.026069;
    const float3 LogColor = log2(max(mul(Color, ToAgx), 1e-10));
    const float3 Position = saturate((LogColor - MinExposure) / (MaxExposure - MinExposure));

    // Two curves that meet at middle gray, 0.18, where the slope is Contrast. Each Scale makes its curve end at 0 or 1.
    const float Gamma = 2.4;
    const float Contrast = 2.4;
    const float Power = 1.5;
    const float PivotX = 10.0 / 16.5;
    const float PivotY = pow(0.18, 1.0 / Gamma);
    const float3 Scale = select(Position < PivotX, -0.5656756067, 0.7151982863);
    const float3 Offset = max(Contrast * (Position - PivotX) / Scale, 0.0);
    const float3 Curve = PivotY + Scale * Offset / pow(1.0 + pow(Offset, Power), 1.0 / Power);
    return saturate(mul(pow(max(Curve, 0.0), Gamma), FromAgx));
}

float4 PixelMain(PFullscreenVertexOutput Input) : SV_Target
{
    Texture2D<float4> Source = ResourceDescriptorHeap[SourceIndex];
    const float4 Color = Source.Sample(LinearClampSampler, Input.TexCoord);

    // Passes of projects can write values below 0 and infinity. 65504 is the largest half.
    return float4(ToneMap(clamp(Color.rgb, 0.0, 65504.0)), Color.a);
}
