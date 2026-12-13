#include "Brdf.hlsl"
#include "Lights.hlsl"
#include "ShadingModel.hlsl"

// Diffuse light in steps. CustomData0.x is the number of steps, or 0 for the default.
float3 Shade(PSurfaceData Surface, PShadingInput Input)
{
    const float Bands = Surface.CustomData0.x > 0.0 ? max(round(Surface.CustomData0.x), 1.0) : 3.0;
    float3 Illuminance = 0.0;
    for (uint Index = 0; Index < GetLightCount(); ++Index)
    {
        const PLightSample Light = SampleLight(GetLight(Index), Input.WorldPosition);
        const float NoL = saturate(dot(Input.Normal, Light.Direction));
        Illuminance += Light.Illuminance * ceil(NoL * Bands) / Bands;
    }
    const float3 Reflected = DiffuseLambert(Surface.DiffuseColor) * Illuminance;
    return Reflected + Surface.DiffuseColor * Frame.AmbientColor * Surface.Occlusion + Surface.Emissive;
}
