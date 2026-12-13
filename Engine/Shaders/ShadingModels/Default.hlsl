#include "Brdf.hlsl"
#include "Lights.hlsl"
#include "ShadingModel.hlsl"

// From the bottom: a diffuse lobe under a GGX specular lobe, a clear coat, and fuzz. Each layer gets the light that the
// layers above do not reflect.
float3 Shade(PSurfaceData Surface, PShadingInput Input)
{
    // Parameters have no limits, but a layer cannot reflect more than all the light.
    Surface.DiffuseColor = saturate(Surface.DiffuseColor);
    Surface.F0 = saturate(Surface.F0);
    Surface.CoatColor = saturate(Surface.CoatColor);
    Surface.FuzzColor = saturate(Surface.FuzzColor);

    const bool bCoat = Surface.Coat > 0.0;
    const float FuzzWeight = max(Surface.FuzzColor.r, max(Surface.FuzzColor.g, Surface.FuzzColor.b));
    const bool bFuzz = FuzzWeight > 0.0;

    float3 F0 = Surface.F0;
    float Roughness = Surface.Roughness;
    float CoatAlbedo = 0.0;
    float3 BaseScale = 1.0;
    float3 EmissiveScale = 1.0;
    if (bCoat)
    {
        const float CoatNoV = saturate(dot(Input.CoatNormal, Input.ViewDirection));
        const float2 Dfg = GetDfg(Surface.CoatRoughness, CoatNoV);
        CoatAlbedo = PE_COAT_F0 * Dfg.x + Dfg.y;
        F0 = GetCoatedF0(Surface.F0, Surface.Coat);
        Roughness = GetCoatedRoughness(Surface.Roughness, Surface.Coat, Surface.CoatRoughness);
        BaseScale = lerp(1.0, Surface.CoatColor * (1.0 - CoatAlbedo), Surface.Coat);
        BaseScale *= GetCoatDarkening(Surface.DiffuseColor, Surface.F0, Roughness, Surface.Coat, CoatNoV);

        // The emission goes through the coat only once.
        EmissiveScale = lerp(1.0, sqrt(Surface.CoatColor) * (1.0 - CoatAlbedo), Surface.Coat);
    }

    PFuzzLobe Fuzz = (PFuzzLobe)0;
    if (bFuzz)
    {
        const float3 Normal = normalize(lerp(Input.Normal, Input.CoatNormal, Surface.Coat));
        Fuzz = GetFuzzLobe(Normal, Input.ViewDirection, Surface.FuzzRoughness);
    }
    const float FuzzScale = 1.0 - FuzzWeight * Fuzz.Albedo;

    const float NoV = saturate(dot(Input.Normal, Input.ViewDirection));
    const PSpecularEnergy Energy = GetSpecularEnergy(F0, Roughness, NoV);
    const float3 DiffuseShare = 1.0 - Energy.Albedo;
    float3 Radiance = FuzzScale * EmissiveScale * Surface.Emissive;
    for (uint Index = 0; Index < GetLightCount(); ++Index)
    {
        const PLightSample Light = SampleLight(GetLight(Index), Input.WorldPosition);
        const float NoL = saturate(dot(Input.Normal, Light.Direction));
        const float VoL = dot(Input.ViewDirection, Light.Direction);
        const float3 Diffuse = DiffuseEon(Surface.DiffuseColor, Surface.Roughness, NoV, NoL, VoL);
        const float3 Specular = SpecularGgx(F0, Roughness, Input.Normal, Input.ViewDirection, Light.Direction);
        float3 Reflected = NoL * BaseScale * (Diffuse * DiffuseShare + Specular * Energy.Scale);
        if (bCoat)
        {
            const float CoatNoL = saturate(dot(Input.CoatNormal, Light.Direction));
            const float3 Coat = SpecularGgx(
                PE_COAT_F0, Surface.CoatRoughness, Input.CoatNormal, Input.ViewDirection, Light.Direction);
            Reflected += CoatNoL * Surface.Coat * Coat;
        }
        if (bFuzz)
        {
            Reflected = FuzzScale * Reflected + Surface.FuzzColor * FuzzLtc(Fuzz, Light.Direction);
        }
        Radiance += Light.Illuminance * Reflected;
    }
    const float3 BaseAmbient = BaseScale * (Surface.DiffuseColor * DiffuseShare + Energy.Albedo);
    const float3 UnderFuzz = BaseAmbient + Surface.Coat * CoatAlbedo;
    const float3 Reflectance = FuzzScale * UnderFuzz + Surface.FuzzColor * Fuzz.Albedo;
    return Radiance + Frame.AmbientColor * Surface.Occlusion * Reflectance;
}
