#pragma once

#include "Core/Misc/Guid.h"

class PAssetManager;

// Assets made by code that every project has.
class PEngineAssets
{
public:
    // 1x1 textures for texture parameters that are not set.
    static constexpr PGuid WhiteTexture = {0x1c9a74e250b84f3d, 0xa37e62d90f1b85c4};
    static constexpr PGuid BlackTexture = {0xd4067b3e8f214ca9, 0x91f5c83a2e70d6b1};
    static constexpr PGuid NormalTexture = {0x7ae35d1806c94b72, 0xb84d1f9736eac05e};

    // The reflectance of the specular lobe, which Brdf.hlsl reads. See DfgTable.h.
    static constexpr PGuid DfgTable = {0x93e2c7051bd64fa8, 0x8f6a20d4e97c3b15};

    // A gray material for meshes without one.
    static constexpr PGuid DefaultMaterial = {0x6b1f0e93d27a4c58, 0x95c4a8e07d316fb2};

    // A ball with a radius of 50 cm, and its only material slot.
    static constexpr PGuid SphereMesh = {0x2e8d5b07c4f1693a, 0xb60c97e1583ad24f};
    static constexpr const char* SphereSlot = "Material";

    // Call it once, before anything else uses the manager.
    static void Create(PAssetManager& AssetManager);
};
