#pragma once

#include "Asset/MaterialData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"

// A material that is loaded. Read it through PAssetManager::GetMaterial().
struct PMaterialAsset
{
    PGuid Guid;
    PString Surface;

    // The GUIDs of the textures are the ones that the registry found.
    PArray<PMaterialValue> Values;
    PString ShadingModel;
    PBlendMode BlendMode = PBlendMode::Opaque;
    float AlphaCutoff = PMaterialData::DefaultAlphaCutoff;
    bool bTwoSided = false;

    // Grows each time the material is loaded again or gets another shading model.
    uint32 Revision = 0;

    // Grows with every change of the members above.
    uint32 ChangeCount = 0;

    // ChangeCount when the members above were the ones of the file: when it was loaded or saved.
    uint32 SavedChangeCount = 0;

    // What PAssetManager::SaveMaterial() wrote, until it is loaded again. Empty if nothing was saved since.
    PString SavedText;
};

using PMaterialAssetHandle = PHandle<PMaterialAsset>;
