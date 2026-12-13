#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Vector.h"

struct PDirectionalLightComponent;
struct PMatrix;
struct PPointLightComponent;
struct PSpotLightComponent;

// Matches PE_LIGHT_DIRECTIONAL and the others in Lights.hlsl.
enum class PLightType : uint32
{
    Directional,
    Point,
    Spot,
};

// What the shaders read for a light. Matches PLightData in Lights.hlsl.
struct PLightData
{
    PVector3 Position;

    // In 1 / cm. 0 for directional lights.
    float InverseRange = 0.0f;

    // The way the light travels.
    PVector3 Direction;
    PLightType Type = PLightType::Directional;

    // The color times lux or candela.
    PVector3 Color;

    // saturate(cos(angle) * SpotScale + SpotOffset) is the cone.
    float SpotScale = 0.0f;
    float SpotOffset = 0.0f;
    PVector3 Padding;

    static PLightData Make(const PDirectionalLightComponent& Light, const PMatrix& LightToWorld);
    static PLightData Make(const PPointLightComponent& Light, const PMatrix& LightToWorld);
    static PLightData Make(const PSpotLightComponent& Light, const PMatrix& LightToWorld);
};

static_assert(sizeof(PLightData) == 64);
