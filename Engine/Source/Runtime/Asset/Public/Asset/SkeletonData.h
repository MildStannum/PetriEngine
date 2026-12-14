#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Transform.h"
#include "Core/Misc/Name.h"
#include "Core/Result.h"

struct PSkeletonBone
{
    PString Name;

    // Index into PSkeletonData::Bones, smaller than the index of this bone. -1 for a root.
    int32 Parent = -1;

    // The pose without an animation, relative to the parent.
    PTransform Reference;

    // From the space of the vertices of the mesh to the space of the bone.
    PMatrix InverseBind;
};

// The bones that deform a mesh, in the units and axes of the engine.
struct PSkeletonData
{
    static constexpr uint32 FormatVersion = 1;
    static constexpr const char* CacheExtension = ".pskel";
    inline static const PName TypeName = "Skeleton";

    // Parents come before their children.
    PArray<PSkeletonBone> Bones;

    void GetReferencePose(PArray<PTransform>& OutLocals) const;

    // Locals has the transform of each bone relative to its parent. The matrices go from the space of the vertices to
    // the space of the parent of the root bones, which the entity of the mesh has.
    void MakeSkinMatrices(const PArray<PTransform>& Locals, PArray<PMatrix>& OutMatrices) const;

    // The file of the cache: the header of cache files, then the members.
    PArray<uint8> Serialize() const;

    // Does not look at the checksum. PAssetImportManager::ReadCache() does.
    static PResult<PSkeletonData> Deserialize(const PArray<uint8>& FileBytes);
};
