#include "Surface.hlsl"

// The specular-glossiness material of glTF (KHR_materials_pbrSpecularGlossiness). The textures have the channels of
// glTF: specular in RGB and glossiness in A.
PE_PARAMETERS_BEGIN(PSpecularGlossinessParameters)
    PE_PARAMETER_COLOR(float4, Diffuse, (1.0, 1.0, 1.0, 1.0))
    PE_PARAMETER_TEXTURE(DiffuseTexture, White)
    PE_PARAMETER_COLOR(float3, Specular, (0.04, 0.04, 0.04))
    PE_PARAMETER_RANGE(float, Glossiness, 0.5, 0.0, 1.0)
    PE_PARAMETER_TEXTURE(SpecularGlossinessTexture, White)
    PE_PARAMETER_TEXTURE(NormalTexture, Normal)
    PE_PARAMETER_RANGE(float, NormalScale, 1.0, 0.0, 2.0)
    PE_PARAMETER_TEXTURE(OcclusionTexture, White)
    PE_PARAMETER_RANGE(float, OcclusionStrength, 1.0, 0.0, 1.0)
    PE_PARAMETER_COLOR(float3, Emissive, (0.0, 0.0, 0.0))
    PE_PARAMETER_TEXTURE(EmissiveTexture, White)
PE_PARAMETERS_END(PSpecularGlossinessParameters, Parameters);

PSurfaceData EvaluateSurface(PSurfaceInput Input)
{
    const float2 TexCoord = Input.TexCoord;
    const float4 Diffuse = Parameters.Diffuse * Input.Color * SampleTexture(Parameters.DiffuseTexture, TexCoord);
    const float4 SpecularGlossiness = SampleTexture(Parameters.SpecularGlossinessTexture, TexCoord);
    const float3 Normal = SampleNormalMap(Parameters.NormalTexture, TexCoord);
    const float Occlusion = SampleTexture(Parameters.OcclusionTexture, TexCoord).r;
    const float3 Specular = Parameters.Specular * SpecularGlossiness.rgb;
    const float Glossiness = Parameters.Glossiness * SpecularGlossiness.a;

    PSurfaceData Surface = MakeDefaultSurface();
    SetSpecularGlossiness(Surface, Diffuse.rgb, Specular, Glossiness);
    Surface.Opacity = Diffuse.a;
    Surface.Normal = normalize(Normal * float3(Parameters.NormalScale.xx, 1.0));
    Surface.Occlusion = lerp(1.0, Occlusion, Parameters.OcclusionStrength);
    Surface.Emissive = Parameters.Emissive * SampleTexture(Parameters.EmissiveTexture, TexCoord).rgb;
    return Surface;
}
