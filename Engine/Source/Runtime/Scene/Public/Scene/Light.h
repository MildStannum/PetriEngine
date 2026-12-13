#pragma once

#include "Core/Math/LinearColor.h"

// Light travels along the forward axis of the entity, and starts at its position.

// The same everywhere, like the sun.
struct PDirectionalLightComponent
{
    // Linear.
    PLinearColor Color = {1.0f, 1.0f, 1.0f, 1.0f};

    // In lux, on a surface that faces the light.
    float Illuminance = 100000.0f;
};

// The same in all directions.
struct PPointLightComponent
{
    // Linear.
    PLinearColor Color = {1.0f, 1.0f, 1.0f, 1.0f};

    // In candela.
    float Intensity = 100.0f;

    // In cm. The light fades to zero there.
    float Range = 1000.0f;
};

struct PSpotLightComponent
{
    // Linear.
    PLinearColor Color = {1.0f, 1.0f, 1.0f, 1.0f};

    // In candela.
    float Intensity = 100.0f;

    // In cm. The light fades to zero there.
    float Range = 1000.0f;

    // In radians, from the axis. The light fades from the inner angle to zero at the outer one.
    float InnerAngle = 0.35f;
    float OuterAngle = 0.6f;
};

// Light that comes from everywhere. Does not use the transform.
struct PAmbientLightComponent
{
    // Linear.
    PLinearColor Color = {1.0f, 1.0f, 1.0f, 1.0f};

    // In nit.
    float Luminance = 5000.0f;
};
