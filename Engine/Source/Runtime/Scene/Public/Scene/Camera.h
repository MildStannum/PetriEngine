#pragma once

#include "Core/Math/Math.h"

// Looks along the forward axis of its entity.
struct PCameraComponent
{
    // In radians.
    float VerticalFov = 1.0471976f;

    // In cm.
    float NearPlane = 10.0f;

    // The exposure. One more halves the brightness of the image.
    float Ev100 = 15.0f;

    // What lighting is multiplied by: a luminance of 1.2 * 2^Ev100 nit becomes 1.
    float GetExposure() const
    {
        return 1.0f / (1.2f * PMath::Pow(2.0f, Ev100));
    }
};
