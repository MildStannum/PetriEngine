#pragma once

#include "Asset/MaterialData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/Misc/Guid.h"

// A material that is loaded. Read it through PAssetManager::GetMaterial().
struct PMaterialAsset
{
    PGuid Guid;
    PString Surface;

    // The GUIDs of the textures are the ones that the registry found.
    PArray<PMaterialValue> Values;
};

using PMaterialAssetHandle = PHandle<PMaterialAsset>;
