#ifndef PE_LIGHTS_HLSL
#define PE_LIGHTS_HLSL

#include "FrameConstants.hlsl"

// The lights of the scene, for every shader:
//
//     for (uint Index = 0; Index < GetLightCount(); ++Index)
//     {
//         const PLightSample Light = SampleLight(GetLight(Index), WorldPosition);
//         Illuminance += Light.Illuminance * saturate(dot(Normal, Light.Direction));
//     }
//
// The ambient light is Frame.AmbientColor. Multiply the result by View.Exposure.

// Matches PLightType in LightData.h.
#define PE_LIGHT_DIRECTIONAL 0
#define PE_LIGHT_POINT 1
#define PE_LIGHT_SPOT 2

// Matches PLightData in LightData.h.
struct PLightData
{
    // In world space. Not used for directional lights.
    float3 Position;

    // In 1 / cm. 0 for directional lights.
    float InverseRange;

    // In world space, the way the light travels. Not used for point lights.
    float3 Direction;
    uint Type;

    // The color times lux for directional lights, and times candela for the others.
    float3 Color;

    // saturate(cos(angle) * SpotScale + SpotOffset) is the cone.
    float SpotScale;
    float SpotOffset;
    float3 Padding;
};

// A light at one point.
struct PLightSample
{
    // In lux, with the color, on a surface that faces the light.
    float3 Illuminance;

    // To the light.
    float3 Direction;
};

uint GetLightCount()
{
    return Frame.LightCount;
}

// The first Frame.DirectionalLightCount lights are the directional ones.
PLightData GetLight(uint Index)
{
    const StructuredBuffer<PLightData> Lights = ResourceDescriptorHeap[Frame.LightBuffer];
    return Lights[Index];
}

PLightSample SampleLight(PLightData Light, float3 WorldPosition)
{
    PLightSample Sample;
    Sample.Illuminance = Light.Color;
    Sample.Direction = -Light.Direction;
    if (Light.Type == PE_LIGHT_DIRECTIONAL)
    {
        return Sample;
    }

    const float3 ToLight = Light.Position - WorldPosition;
    const float SquaredDistance = dot(ToLight, ToLight);
    const float RangeFraction = SquaredDistance * Light.InverseRange * Light.InverseRange;
    const float Window = saturate(1.0 - RangeFraction * RangeFraction);

    // Candela divided by squared meters is lux. Not closer than 1 cm, so that it stays finite.
    const float SquaredMeters = max(SquaredDistance, 1.0) * 1.0e-4;
    Sample.Illuminance *= Window * Window / SquaredMeters;
    Sample.Direction = ToLight / sqrt(max(SquaredDistance, 1.0e-4));
    if (Light.Type == PE_LIGHT_SPOT)
    {
        const float Cone = saturate(dot(-Sample.Direction, Light.Direction) * Light.SpotScale + Light.SpotOffset);
        Sample.Illuminance *= Cone * Cone;
    }
    return Sample;
}

#endif
