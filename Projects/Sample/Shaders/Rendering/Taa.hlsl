#include "/Project/Shaders/Rendering/GBufferData.hlsl"
#include "Bindings.hlsl"
#include "Fullscreen.hlsl"
#include "ViewConstants.hlsl"

// Matches PTaaConstants in Taa.cpp. The index of a texture that is not there is 0xFFFFFFFF.
cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint ColorIndex;
    uint DepthIndex;
    uint VelocityIndex;
    uint HistoryIndex;

    // Of this frame, from 0 to 1.
    float Weight;
};

struct PTaaOutput
{
    float4 Color : SV_Target0;

    // The same, for the next frame.
    float4 History : SV_Target1;
};

// Uses the closest of the pixels around, so that the edge of an object moves with the object.
float2 GetVelocity(int2 Pixel)
{
    const Texture2D<float> Depth = ResourceDescriptorHeap[DepthIndex];
    const int2 Last = int2(View.ViewSize) - 1;
    int2 Closest = Pixel;
    float ClosestDepth = Depth[Pixel];
    for (int Y = -1; Y <= 1; ++Y)
    {
        for (int X = -1; X <= 1; ++X)
        {
            const int2 Neighbor = clamp(Pixel + int2(X, Y), 0, Last);
            const float NeighborDepth = Depth[Neighbor];
            if (NeighborDepth > ClosestDepth)
            {
                Closest = Neighbor;
                ClosestDepth = NeighborDepth;
            }
        }
    }

    if (VelocityIndex != 0xFFFFFFFF)
    {
        const Texture2D<float2> Velocities = ResourceDescriptorHeap[VelocityIndex];
        const float2 Velocity = Velocities[Closest];
        if (HasVelocity(Velocity))
        {
            return Velocity;
        }
    }

    // Only the camera moved. Without a division by w, because it is zero at infinity, where nothing was drawn.
    const float2 TexCoord = (Closest + 0.5) * View.InverseViewSize;
    const float4 Clip = float4(TexCoord * float2(2.0, -2.0) + float2(-1.0, 1.0), ClosestDepth, 1.0);
    const float4 PrevClip = mul(mul(Clip, View.ClipToWorld), View.PrevWorldToClip);
    return MakeVelocity(Clip.xy, Clip.w, PrevClip.xy, PrevClip.w, View.Jitter);
}

float3 Resolve(int2 Pixel, float2 TexCoord)
{
    const Texture2D<float4> Colors = ResourceDescriptorHeap[ColorIndex];
    const float3 Color = Colors[Pixel].rgb;
    if (HistoryIndex == 0xFFFFFFFF)
    {
        return Color;
    }
    const float2 PrevTexCoord = TexCoord - GetVelocity(Pixel);
    if (any(PrevTexCoord != saturate(PrevTexCoord)))
    {
        return Color;
    }

    // A color that none of the pixels around has is of something that is not here any more.
    const int2 Last = int2(View.ViewSize) - 1;
    float3 Min = Color;
    float3 Max = Color;
    for (int Y = -1; Y <= 1; ++Y)
    {
        for (int X = -1; X <= 1; ++X)
        {
            const float3 Neighbor = Colors[clamp(Pixel + int2(X, Y), 0, Last)].rgb;
            Min = min(Min, Neighbor);
            Max = max(Max, Neighbor);
        }
    }
    const Texture2D<float4> History = ResourceDescriptorHeap[HistoryIndex];
    const float3 PrevColor = History.SampleLevel(LinearClampSampler, PrevTexCoord, 0.0).rgb;
    return lerp(clamp(PrevColor, Min, Max), Color, Weight);
}

PTaaOutput PixelMain(PFullscreenVertexOutput Input)
{
    PTaaOutput Output;
    Output.Color = float4(Resolve(int2(Input.Position.xy), Input.TexCoord), 1.0);
    Output.History = Output.Color;
    return Output;
}
