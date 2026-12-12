#pragma once

// Looks along the forward axis of its entity.
struct PCameraComponent
{
    // In radians.
    float VerticalFov = 1.0471976f;

    // In cm.
    float NearPlane = 10.0f;
};
