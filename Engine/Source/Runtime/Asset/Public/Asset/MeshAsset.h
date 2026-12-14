#pragma once

#include "Asset/MeshData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Guid.h"
#include "RHI/Buffer.h"
#include "RHI/Pipeline.h"

// How far a morph target with a weight of 1 moves a vertex. Matches PMorphVertex in Skinning.hlsl.
struct PMeshMorphVertex
{
    PVector3 PositionDelta;
    PVector3 NormalDelta;
};

// A mesh that is loaded. Read it through PAssetManager::GetMesh().
struct PMeshAsset
{
    static constexpr int32 StreamCount = 3;

    // The stream for the positions of the last frame. The same buffer as stream 0 if the vertices do not move.
    static constexpr int32 PrevPositionStream = 3;

    PGuid Guid;
    int32 VertexCount = 0;
    int32 IndexCount = 0;

    // The GUIDs of the materials are the ones that the registry found.
    PArray<PMeshSection> Sections;
    PVector3 BoundsMin;
    PVector3 BoundsMax;

    // Drawable from the first frame after the load. Do not keep them: a reimport replaces them.
    // Shaders can also read each of them as a StructuredBuffer.
    PBufferHandle VertexBuffers[StreamCount];
    PBufferHandle IndexBuffer;

    // A PMeshSkinVertex for each vertex. Invalid if no bones move the mesh.
    PBufferHandle SkinBuffer;

    // How many bones the skeleton must have at least.
    int32 BoneCount = 0;

    // A PMeshMorphVertex for each vertex of the first morph target, then of the next ones. Invalid without targets.
    PBufferHandle MorphBuffer;
    int32 MorphTargetCount = 0;

    // Empty, or one for each morph target.
    PArray<float> DefaultMorphWeights;

    // The same for every mesh. Matches PMeshVertex in MeshVertex.hlsl.
    static const PVertexLayout& GetVertexLayout();
};

using PMeshAssetHandle = PHandle<PMeshAsset>;

// The bytes of the vertex buffers of a mesh.
struct PMeshStreams
{
    // The size of a vertex in each stream.
    static constexpr uint32 Strides[PMeshAsset::StreamCount] = {12, 28, 12};

    PArray<uint8> Bytes[PMeshAsset::StreamCount];

    // Gives defaults to the attributes that the mesh does not have.
    static PMeshStreams Make(const PMeshData& Data);
    static PArray<PMeshMorphVertex> MakeMorphVertices(const PMeshData& Data);
};
