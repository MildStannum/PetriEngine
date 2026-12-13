#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Vector.h"

// Matches PFrameConstants in FrameConstants.hlsl.
struct PFrameConstants
{
    // In nit, the sum of the ambient lights.
    PVector3 AmbientColor;

    // The index of the light buffer in the descriptor heap.
    uint32 LightBuffer = 0;
    uint32 LightCount = 0;

    // They come first in the buffer.
    uint32 DirectionalLightCount = 0;
    PVector2 Padding;
};

static_assert(sizeof(PFrameConstants) == 32);
