#include "/Project/Shaders/Rendering/SamplePassConstants.hlsl"
#include "DefaultShading.hlsl"

// The default shading model of the engine with shadows.
float3 Shade(PSurfaceData Surface, PShadingInput Input)
{
    const PDefaultShading Shading = PrepareDefaultShading(Surface, Input);
    float3 Radiance = GetDefaultEmission(Shading);
    for (uint Index = 0; Index < GetLightCount(); ++Index)
    {
        const float Visibility = GetShadowVisibility(Index, Input.WorldPosition, Input.Normal);
        Radiance += Visibility * ShadeDefaultLight(Shading, SampleLight(GetLight(Index), Input.WorldPosition));
    }
    return Radiance + ShadeDefaultAmbient(Shading, Frame.AmbientColor);
}
