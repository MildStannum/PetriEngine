#include "Bindings.hlsl"
#include "TangentSpace.hlsl"

// Moves the vertices of a mesh with its morph targets, then with the matrices of its bones. The output is what the mesh
// passes draw.

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint ObjectBuffer;
    uint ObjectIndex;
};

static const uint InvalidDescriptorIndex = 0xFFFFFFFF;

// Matches PRenderer::PSkinningObject in Renderer.h.
struct PSkinningObject
{
    uint PositionBuffer;
    uint NormalBuffer;

    // InvalidDescriptorIndex if no bones move the object.
    uint SkinBuffer;
    uint MatrixBuffer;
    uint FirstMatrix;
    uint MorphBuffer;
    uint WeightBuffer;
    uint FirstWeight;

    // 0 if no morph targets move the object.
    uint WeightCount;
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

// Matches PMeshMorphVertex in MeshAsset.h.
struct PMorphVertex
{
    float3 PositionDelta;
    float3 NormalDelta;
};

float3 NormalizeOrZero(float3 Vector)
{
    return Vector / max(length(Vector), 1e-8);
}

void ApplyMorphTargets(PSkinningObject Object, uint VertexIndex, inout float3 Position, inout float3 Normal)
{
    StructuredBuffer<PMorphVertex> MorphVertices = ResourceDescriptorHeap[Object.MorphBuffer];
    StructuredBuffer<float> Weights = ResourceDescriptorHeap[Object.WeightBuffer];
    for (uint Target = 0; Target < Object.WeightCount; ++Target)
    {
        const float Weight = Weights[Object.FirstWeight + Target];
        if (Weight != 0.0)
        {
            const PMorphVertex MorphVertex = MorphVertices[Target * Object.VertexCount + VertexIndex];
            Position += MorphVertex.PositionDelta * Weight;
            Normal += MorphVertex.NormalDelta * Weight;
        }
    }
    Normal = NormalizeOrZero(Normal);
}

void ApplyBones(
    PSkinningObject Object, uint VertexIndex, inout float3 Position, inout float3 Normal, inout float4 Tangent)
{
    StructuredBuffer<PSkinVertex> SkinVertices = ResourceDescriptorHeap[Object.SkinBuffer];
    StructuredBuffer<float4x4> Matrices = ResourceDescriptorHeap[Object.MatrixBuffer];
    const PSkinVertex SkinVertex = SkinVertices[VertexIndex];
    const uint4 Bones = uint4(SkinVertex.Bones & 0xFFFF, SkinVertex.Bones >> 16).xzyw + Object.FirstMatrix;
    float4x4 Skin = Matrices[Bones.x] * SkinVertex.Weights.x;
    Skin += Matrices[Bones.y] * SkinVertex.Weights.y;
    Skin += Matrices[Bones.z] * SkinVertex.Weights.z;
    Skin += Matrices[Bones.w] * SkinVertex.Weights.w;
    Position = mul(float4(Position, 1.0), Skin).xyz;

    // Without the inverse transpose, so the normals are only right for bones whose scale is the same on all axes.
    Normal = NormalizeOrZero(mul(Normal, (float3x3)Skin));
    Tangent = TransformTangent(Tangent, Skin);
}

[numthreads(64, 1, 1)]
void ComputeMain(uint VertexIndex : SV_DispatchThreadID)
{
    StructuredBuffer<PSkinningObject> Objects = ResourceDescriptorHeap[ObjectBuffer];
    const PSkinningObject Object = Objects[ObjectIndex];
    if (VertexIndex >= Object.VertexCount)
    {
        return;
    }
    StructuredBuffer<float3> Positions = ResourceDescriptorHeap[Object.PositionBuffer];
    StructuredBuffer<PNormalVertex> Normals = ResourceDescriptorHeap[Object.NormalBuffer];
    float3 Position = Positions[VertexIndex];
    PNormalVertex Output = Normals[VertexIndex];
    if (Object.WeightCount > 0)
    {
        ApplyMorphTargets(Object, VertexIndex, Position, Output.Normal);
    }
    if (Object.SkinBuffer != InvalidDescriptorIndex)
    {
        ApplyBones(Object, VertexIndex, Position, Output.Normal, Output.Tangent);
    }

    RWStructuredBuffer<float3> OutPositions = ResourceDescriptorHeap[Object.OutPositionBuffer];
    RWStructuredBuffer<PNormalVertex> OutNormals = ResourceDescriptorHeap[Object.OutNormalBuffer];
    OutPositions[VertexIndex] = Position;
    OutNormals[VertexIndex] = Output;
}
