#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Vector.h"

// What the shading models of the project read. Matches PSamplePassConstants in SamplePassConstants.hlsl.
struct PSamplePassConstants
{
    static constexpr uint32 InvalidIndex = 0xFFFFFFFF;

    PMatrix WorldToShadow;

    // InvalidIndex without shadows.
    uint32 ShadowMapIndex = InvalidIndex;

    // Of the light in the light buffer.
    uint32 ShadowLightIndex = InvalidIndex;

    // In cm.
    float ShadowNormalOffset = 0.0f;

    // In texture coordinates.
    float ShadowTexelSize = 0.0f;

    // Cubes. InvalidIndex without the light of an environment.
    uint32 IblIrradianceIndex = InvalidIndex;
    uint32 IblPrefilteredIndex = InvalidIndex;

    // In nit.
    float IblIntensity = 0.0f;

    // The mip of the prefiltered cube for a roughness of 1.
    float IblLastMip = 0.0f;

    // The cosine and the sine of the angle.
    PVector2 IblRotation;
    PVector2 Padding;
};

static_assert(sizeof(PSamplePassConstants) == 112);
