#include "/Project/Shaders/Rendering/SamplePassConstants.hlsl"
#include "DefaultShading.hlsl"

// The default shading model of the engine with shadows and the light of an environment.
float3 Shade(PSurfaceData Surface, PShadingInput Input)
{
    const PDefaultShading Shading = PrepareDefaultShading(Surface, Input);
    float3 Radiance = GetDefaultEmission(Shading);
    for (uint Index = 0; Index < GetLightCount(); ++Index)
    {
        const float Visibility = GetShadowVisibility(Index, Input.WorldPosition, Input.GeometricNormal);
        Radiance += Visibility * ShadeDefaultLight(Shading, SampleLight(GetLight(Index), Input.WorldPosition));
    }

    const float3 Ambient = Frame.AmbientColor;
    const float3 Diffuse = SampleIblDiffuse(Input.Normal);
    const float3 Specular = SampleIblSpecular(Input.Normal, Input.ViewDirection, Shading.Roughness);
    float3 Coat = 0.0;
    if (Shading.bCoat)
    {
        Coat = SampleIblSpecular(Input.CoatNormal, Input.ViewDirection, Surface.CoatRoughness);
    }
    return Radiance + ShadeDefaultAmbient(Shading, Ambient + Diffuse, Ambient + Specular, Ambient + Coat);
}
