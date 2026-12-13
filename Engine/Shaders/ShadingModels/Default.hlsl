#include "DefaultShading.hlsl"

float3 Shade(PSurfaceData Surface, PShadingInput Input)
{
    const PDefaultShading Shading = PrepareDefaultShading(Surface, Input);
    float3 Radiance = GetDefaultEmission(Shading);
    for (uint Index = 0; Index < GetLightCount(); ++Index)
    {
        Radiance += ShadeDefaultLight(Shading, SampleLight(GetLight(Index), Input.WorldPosition));
    }
    return Radiance + ShadeDefaultAmbient(Shading, Frame.AmbientColor);
}
