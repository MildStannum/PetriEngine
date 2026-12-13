// For a surface file that has StandardParameters.hlsl in its group, which must come before this file.
PSurfaceData EvaluateStandardSurface(PSurfaceInput Input)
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
