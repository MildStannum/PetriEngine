#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"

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
};

static_assert(sizeof(PSamplePassConstants) == 80);
