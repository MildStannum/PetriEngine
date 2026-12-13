#include "Surface.hlsl"

PE_PARAMETERS_BEGIN(PStandardParameters)
    PE_PARAMETER_COLOR(float4, BaseColor, (1.0, 1.0, 1.0, 1.0))
    PE_PARAMETER_RANGE(float, Metallic, 0.0, 0.0, 1.0)
    PE_PARAMETER_RANGE(float, Roughness, 0.5, 0.0, 1.0)
    PE_PARAMETER_COLOR(float3, Emissive, (0.0, 0.0, 0.0))
PE_PARAMETERS_END(PStandardParameters, Parameters);

PSurfaceData EvaluateSurface(PSurfaceInput Input)
{
    PSurfaceData Surface = MakeDefaultSurface();
    Surface.BaseColor = Parameters.BaseColor.rgb * Input.Color.rgb;
    Surface.Opacity = Parameters.BaseColor.a * Input.Color.a;
    Surface.Metallic = Parameters.Metallic;
    Surface.Roughness = Parameters.Roughness;
    Surface.Emissive = Parameters.Emissive;
    return Surface;
}
