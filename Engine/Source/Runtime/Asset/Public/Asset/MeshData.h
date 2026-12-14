#pragma once

#include "Asset/AssetReference.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Math/LinearColor.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Name.h"
#include "Core/Result.h"

struct PMeshSection
{
    PString MaterialSlot;

    // The default material of the slot. Not valid if it has none.
    PAssetReference Material;
    uint32 FirstIndex = 0;
    uint32 IndexCount = 0;
};

// The bones that move a vertex.
struct PMeshSkinVertex
{
    uint16 Bones[4] = {};

    // Their sum is 1.
    float Weights[4] = {};
};

// A shape that the vertices can move towards. The weight of a target scales its deltas.
struct PMeshMorphTarget
{
    PString Name;

    // One for each vertex. Added to the position.
    PArray<PVector3> PositionDeltas;

    // Empty, or one for each vertex. Added to the normal, which is normalized afterwards.
    PArray<PVector3> NormalDeltas;
};

// A mesh in the units and axes of the engine. What an importer makes and the cache keeps.
struct PMeshData
{
    static constexpr uint32 FormatVersion = 5;
    static constexpr const char* CacheExtension = ".pmesh";
    inline static const PName TypeName = "Mesh";

    PArray<PVector3> Positions;
    PArray<PVector3> Normals;

    // Empty, or one for each vertex. The bitangent is cross(Normal, Tangent.xyz) * Tangent.w.
    PArray<PVector4> Tangents;

    // Empty, or one for each vertex. (0, 0) is the top left of the texture.
    PArray<PVector2> TexCoords;

    // Empty, or one for each vertex.
    PArray<PLinearColor> Colors;

    // Empty, or one for each vertex. The bones are those of the skeleton that the mesh was imported with.
    PArray<PMeshSkinVertex> SkinVertices;

    // Added before the bones move the vertices.
    PArray<PMeshMorphTarget> MorphTargets;

    // Empty, or one for each target.
    PArray<float> DefaultMorphWeights;

    // Triangle list. Clockwise triangles are front faces.
    PArray<uint32> Indices;

    // Only the triangles of a section are drawn.
    PArray<PMeshSection> Sections;

    // Without the morph targets. Of a mesh with bones, for the reference pose of its skeleton.
    PVector3 BoundsMin;
    PVector3 BoundsMax;

    // Makes the tangents for normal maps with MikkTSpace, for the vertices and triangles from these to the end. Adds
    // copies of vertices that need more than one tangent. Does nothing without texture coordinates.
    void ComputeTangents(int32 FirstVertex = 0, int32 FirstIndex = 0);

    // The file of the cache: a header with the type, FormatVersion and a checksum, then the arrays.
    PArray<uint8> Serialize() const;

    // Does not look at the checksum. PAssetImportManager::ReadCache() does.
    static PResult<PMeshData> Deserialize(const PArray<uint8>& Bytes);
};
