#pragma once

#include "Asset/SkeletonData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Misc/Guid.h"

// A skeleton that is loaded. Read it through PAssetManager::GetSkeleton().
struct PSkeletonAsset
{
    PGuid Guid;
    PSkeletonData Data;

    // One for each bone.
    PArray<PMatrix> ReferenceSkinMatrices;

    // Grows each time the skeleton is loaded again.
    uint32 Revision = 0;
};

using PSkeletonAssetHandle = PHandle<PSkeletonAsset>;
