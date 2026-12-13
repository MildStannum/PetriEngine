#include "Brdf.hlsl"
#include "Lights.hlsl"
#include "ShadingModel.hlsl"

// A diffuse lobe under a GGX specular lobe.
float3 Shade(PSurfaceData Surface, PShadingInput Input)
{
    const float NoV = saturate(dot(Input.Normal, Input.ViewDirection));
    const PSpecularEnergy Energy = GetSpecularEnergy(Surface.F0, Surface.Roughness, NoV);
    const float3 DiffuseColor = Surface.DiffuseColor * (1.0 - Energy.Albedo);
    const float3 Diffuse = DiffuseLambert(DiffuseColor);
    float3 Radiance = Surface.Emissive;
    for (uint Index = 0; Index < GetLightCount(); ++Index)
    {
        const PLightSample Light = SampleLight(GetLight(Index), Input.WorldPosition);
        const float NoL = saturate(dot(Input.Normal, Light.Direction));
        const float3 Specular = SpecularGgx(
            Surface.F0, Surface.Roughness, Input.Normal, Input.ViewDirection, Light.Direction);
        Radiance += Light.Illuminance * NoL * (Diffuse + Specular * Energy.Scale);
    }
    return Radiance + Frame.AmbientColor * Surface.Occlusion * (DiffuseColor + Energy.Albedo);
}
