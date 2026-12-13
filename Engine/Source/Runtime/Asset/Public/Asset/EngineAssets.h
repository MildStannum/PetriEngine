#pragma once

#include "Core/Misc/Guid.h"

class PAssetManager;

// Assets made by code that every project has.
class PEngineAssets
{
public:
    // A gray material for meshes without one.
    static constexpr PGuid DefaultMaterial = {0x6b1f0e93d27a4c58, 0x95c4a8e07d316fb2};

    // Call it once, before anything else uses the manager.
    static void Create(PAssetManager& AssetManager);
};
