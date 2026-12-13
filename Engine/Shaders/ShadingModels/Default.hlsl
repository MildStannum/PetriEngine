#include "Brdf.hlsl"
#include "Lights.hlsl"
#include "ShadingModel.hlsl"

// A diffuse lobe and a GGX specular lobe.
float3 Shade(PSurfaceData Surface, PShadingInput Input)
{
    const float3 Diffuse = DiffuseLambert(Surface.DiffuseColor);
    float3 Radiance = Surface.Emissive;
    for (uint Index = 0; Index < GetLightCount(); ++Index)
    {
        const PLightSample Light = SampleLight(GetLight(Index), Input.WorldPosition);
        const float NoL = saturate(dot(Input.Normal, Light.Direction));
        const float3 Specular = SpecularGgx(
            Surface.F0, Surface.Roughness, Input.Normal, Input.ViewDirection, Light.Direction);
        Radiance += Light.Illuminance * NoL * (Diffuse + Specular);
    }

    const float NoV = saturate(dot(Input.Normal, Input.ViewDirection));
    const float3 AmbientSpecular = AmbientSpecularGgx(Surface.F0, Surface.Roughness, NoV);
    return Radiance + Frame.AmbientColor * Surface.Occlusion * (Surface.DiffuseColor + AmbientSpecular);
}
