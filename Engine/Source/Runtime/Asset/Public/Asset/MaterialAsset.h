#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"

struct PMaterialValue
{
    // Of a parameter of the surface.
    PString Name;

    // One number for each component of the parameter, or one for all of them. Empty for a texture.
    PArray<double> Components;

    // The asset for a texture parameter.
    PGuid Texture;
};

// What a material file will hold.
struct PMaterialData
{
    inline static const PName TypeName = "Material";

    // The virtual path of the surface shader.
    PString Surface;

    // The other parameters have their defaults in HLSL.
    PArray<PMaterialValue> Values;
};

// A material that is loaded. Read it through PAssetManager::GetMaterial().
struct PMaterialAsset
{
    PGuid Guid;
    PString Surface;
    PArray<PMaterialValue> Values;
};

using PMaterialAssetHandle = PHandle<PMaterialAsset>;
