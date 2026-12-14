#include "Bindings.hlsl"
#include "TangentSpace.hlsl"

// Moves the vertices of a mesh with the matrices of its bones. The output is what the mesh passes draw.

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint PositionBuffer;
    uint NormalBuffer;
    uint SkinBuffer;
    uint MatrixBuffer;
    uint FirstMatrix;
    uint OutPositionBuffer;
    uint OutNormalBuffer;
    uint VertexCount;
};

// Matches the second stream of PMeshAsset::GetVertexLayout().
struct PNormalVertex
{
    float3 Normal;
    float4 Tangent;
};

// Matches PMeshSkinVertex in MeshData.h.
struct PSkinVertex
{
    // 16 bits for each.
    uint2 Bones;
    float4 Weights;
};

[numthreads(64, 1, 1)]
void ComputeMain(uint VertexIndex : SV_DispatchThreadID)
{
    if (VertexIndex >= VertexCount)
    {
        return;
    }
    StructuredBuffer<float3> Positions = ResourceDescriptorHeap[PositionBuffer];
    StructuredBuffer<PNormalVertex> Normals = ResourceDescriptorHeap[NormalBuffer];
    StructuredBuffer<PSkinVertex> SkinVertices = ResourceDescriptorHeap[SkinBuffer];
    StructuredBuffer<float4x4> Matrices = ResourceDescriptorHeap[MatrixBuffer];
    RWStructuredBuffer<float3> OutPositions = ResourceDescriptorHeap[OutPositionBuffer];
    RWStructuredBuffer<PNormalVertex> OutNormals = ResourceDescriptorHeap[OutNormalBuffer];

    const PSkinVertex SkinVertex = SkinVertices[VertexIndex];
    const uint4 Bones = uint4(SkinVertex.Bones & 0xFFFF, SkinVertex.Bones >> 16).xzyw + FirstMatrix;
    float4x4 Skin = Matrices[Bones.x] * SkinVertex.Weights.x;
    Skin += Matrices[Bones.y] * SkinVertex.Weights.y;
    Skin += Matrices[Bones.z] * SkinVertex.Weights.z;
    Skin += Matrices[Bones.w] * SkinVertex.Weights.w;
    OutPositions[VertexIndex] = mul(float4(Positions[VertexIndex], 1.0), Skin).xyz;

    // Without the inverse transpose, so the normals are only right for bones whose scale is the same on all axes.
    const PNormalVertex Source = Normals[VertexIndex];
    const float3 Normal = mul(Source.Normal, (float3x3)Skin);
    PNormalVertex Output;
    Output.Normal = Normal / max(length(Normal), 1e-8);
    Output.Tangent = TransformTangent(Source.Tangent, Skin);
    OutNormals[VertexIndex] = Output;
}
