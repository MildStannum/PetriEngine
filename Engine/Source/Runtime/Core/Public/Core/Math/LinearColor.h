#pragma once

// Linear-space color.
struct PLinearColor
{
    float R = 0.0f;
    float G = 0.0f;
    float B = 0.0f;
    float A = 1.0f;

    friend bool operator==(const PLinearColor&, const PLinearColor&) = default;
};
