#ifndef PE_TANGENT_SPACE_HLSL
#define PE_TANGENT_SPACE_HLSL

// For the vertex shader. Takes and gives the tangent as in PMeshVertex.
float4 TransformTangent(float4 Tangent, float4x4 ObjectToWorld)
{
    const float3x3 Linear = (float3x3)ObjectToWorld;
    const float3 Direction = mul(Tangent.xyz, Linear);

    // A mirror flips the cross product that makes the bitangent. A file can have a tangent of zero.
    const float Sign = determinant(Linear) < 0.0 ? -Tangent.w : Tangent.w;
    return float4(Direction / max(length(Direction), 1e-8), Sign);
}

// Moves a normal of a normal map to world space. The normal and the tangent are the interpolated ones of the vertices,
// which must be normalized in the vertex shader and not after it, as MikkTSpace defines.
float3 TangentToWorld(float3 Normal, float3 WorldNormal, float4 WorldTangent)
{
    const float3 WorldBitangent = cross(WorldNormal, WorldTangent.xyz) * WorldTangent.w;
    return normalize(Normal.x * WorldTangent.xyz + Normal.y * WorldBitangent + Normal.z * WorldNormal);
}

#endif
