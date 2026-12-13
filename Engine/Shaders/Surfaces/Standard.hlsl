#include "Surface.hlsl"

// The metallic-roughness material of glTF. The textures have the channels of glTF.
PE_PARAMETERS_BEGIN(PStandardParameters)
    PE_PARAMETER_COLOR(float4, BaseColor, (1.0, 1.0, 1.0, 1.0))
    PE_PARAMETER_TEXTURE(BaseColorTexture, White)
    PE_PARAMETER_RANGE(float, Metallic, 0.0, 0.0, 1.0)
    PE_PARAMETER_RANGE(float, Roughness, 0.5, 0.0, 1.0)
    PE_PARAMETER_TEXTURE(MetallicRoughnessTexture, White)
    PE_PARAMETER_TEXTURE(NormalTexture, Normal)
    PE_PARAMETER_RANGE(float, NormalScale, 1.0, 0.0, 2.0)
    PE_PARAMETER_TEXTURE(OcclusionTexture, White)
    PE_PARAMETER_RANGE(float, OcclusionStrength, 1.0, 0.0, 1.0)
    PE_PARAMETER_COLOR(float3, Emissive, (0.0, 0.0, 0.0))
    PE_PARAMETER_TEXTURE(EmissiveTexture, White)
PE_PARAMETERS_END(PStandardParameters, Parameters);

PSurfaceData EvaluateSurface(PSurfaceInput Input)
{
    const float2 TexCoord = Input.TexCoord;
    const float4 BaseColor = Parameters.BaseColor * Input.Color * SampleTexture(Parameters.BaseColorTexture, TexCoord);
    const float4 MetallicRoughness = SampleTexture(Parameters.MetallicRoughnessTexture, TexCoord);
    const float3 Normal = SampleNormalMap(Parameters.NormalTexture, TexCoord);
    const float Occlusion = SampleTexture(Parameters.OcclusionTexture, TexCoord).r;

    const float Metallic = Parameters.Metallic * MetallicRoughness.b;
    const float Roughness = Parameters.Roughness * MetallicRoughness.g;

    PSurfaceData Surface = MakeDefaultSurface();
    SetMetallicRoughness(Surface, BaseColor.rgb, Metallic, Roughness);
    Surface.Opacity = BaseColor.a;
    Surface.Normal = normalize(Normal * float3(Parameters.NormalScale.xx, 1.0));
    Surface.Occlusion = lerp(1.0, Occlusion, Parameters.OcclusionStrength);
    Surface.Emissive = Parameters.Emissive * SampleTexture(Parameters.EmissiveTexture, TexCoord).rgb;
    return Surface;
}
