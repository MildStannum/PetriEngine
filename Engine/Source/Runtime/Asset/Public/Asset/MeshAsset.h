#pragma once

#include "Asset/MeshData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Guid.h"
#include "RHI/Buffer.h"
#include "RHI/Pipeline.h"

// A mesh that is loaded. Read it through PAssetManager::GetMesh().
struct PMeshAsset
{
    static constexpr int32 StreamCount = 3;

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
};
