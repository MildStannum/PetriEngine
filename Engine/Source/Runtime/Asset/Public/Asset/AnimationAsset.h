#pragma once

#include "Asset/AnimationData.h"
#include "Core/Containers/Handle.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"

// An animation that is loaded. Read it through PAssetManager::GetAnimation().
struct PAnimationAsset
{
    PGuid Guid;
    PAnimationData Data;

    // Grows each time the animation is loaded again.
    uint32 Revision = 0;
};

using PAnimationAssetHandle = PHandle<PAnimationAsset>;
