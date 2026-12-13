#pragma once

#include "Asset/TextureData.h"
#include "Core/CoreTypes.h"

// The share of a light from everywhere that the specular lobe of Brdf.hlsl reflects is F0 * R + G of this table.
// U is the cosine between the normal and the view direction, and V is the roughness.
class PDfgTable
{
public:
    static constexpr int32 Width = 128;
    static constexpr int32 Height = 32;

    static PTextureData Make();
};
