#ifndef PE_MESH_VERTEX_HLSL
#define PE_MESH_VERTEX_HLSL

// Matches PMeshAsset::GetVertexLayout() in MeshAsset.h. Every mesh asset has all of them.
struct PMeshVertex
{
    float3 Position : POSITION;
    float3 Normal : NORMAL;

    // The bitangent is cross(Normal, Tangent.xyz) * Tangent.w.
    float4 Tangent : TANGENT;

    // (0, 0) is the top left of the texture.
    float2 TexCoord : TEXCOORD0;

    // Linear.
    float4 Color : COLOR0;

    // Position in the last frame. Differs if bones move the mesh.
    float3 PrevPosition : PREVPOSITION;
};

#endif
