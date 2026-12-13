#include "Surface.hlsl"

// Standard.hlsl with a clear coat and fuzz, which are KHR_materials_clearcoat and KHR_materials_sheen in glTF. The
// textures have the channels of glTF: the coat in R, its roughness in G, and the roughness of the fuzz in A.
PE_PARAMETERS_BEGIN(PStandardCoatFuzzParameters)
#include "/Engine/Shaders/Private/StandardParameters.hlsl"
    PE_PARAMETER_RANGE(float, Coat, 0.0, 0.0, 1.0)
    PE_PARAMETER_TEXTURE(CoatTexture, White)
    PE_PARAMETER_RANGE(float, CoatRoughness, 0.0, 0.0, 1.0)
    PE_PARAMETER_TEXTURE(CoatRoughnessTexture, White)
    PE_PARAMETER_TEXTURE(CoatNormalTexture, Normal)
    PE_PARAMETER_RANGE(float, CoatNormalScale, 1.0, 0.0, 2.0)
    PE_PARAMETER_COLOR(float3, CoatColor, (1.0, 1.0, 1.0))
    PE_PARAMETER_COLOR(float3, FuzzColor, (0.0, 0.0, 0.0))
    PE_PARAMETER_TEXTURE(FuzzColorTexture, White)
    PE_PARAMETER_RANGE(float, FuzzRoughness, 0.5, 0.0, 1.0)
    PE_PARAMETER_TEXTURE(FuzzRoughnessTexture, White)
PE_PARAMETERS_END(PStandardCoatFuzzParameters, Parameters);

#include "/Engine/Shaders/Private/StandardSurface.hlsl"

PSurfaceData EvaluateSurface(PSurfaceInput Input)
{
    const float2 TexCoord = Input.TexCoord;
    const float3 CoatNormal = SampleNormalMap(Parameters.CoatNormalTexture, TexCoord);

    PSurfaceData Surface = EvaluateStandardSurface(Input);
    Surface.Coat = Parameters.Coat * SampleTexture(Parameters.CoatTexture, TexCoord).r;
    Surface.CoatColor = Parameters.CoatColor;
    Surface.CoatRoughness = Parameters.CoatRoughness * SampleTexture(Parameters.CoatRoughnessTexture, TexCoord).g;
    Surface.CoatNormal = normalize(CoatNormal * float3(Parameters.CoatNormalScale.xx, 1.0));
    Surface.FuzzColor = Parameters.FuzzColor * SampleTexture(Parameters.FuzzColorTexture, TexCoord).rgb;
    Surface.FuzzRoughness = Parameters.FuzzRoughness * SampleTexture(Parameters.FuzzRoughnessTexture, TexCoord).a;
    return Surface;
}
