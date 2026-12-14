#pragma once

#include "Core/Containers/Array.h"
#include "Core/Math/Matrix.h"
#include "Core/Misc/Guid.h"

// The pose of the mesh of the same entity.
struct PSkeletonComponent
{
    // A skeleton asset.
    PGuid Skeleton;

    // PSkeletonData::MakeSkinMatrices() of the pose. Not in scene files. PAnimationSystem writes it.
    // The pose is PSkeletonAsset::ReferenceSkinMatrices if there is not one for each bone.
    PArray<PMatrix> SkinMatrices;
};
