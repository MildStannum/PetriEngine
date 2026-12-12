#pragma once

#include "Core/Math/Matrix.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Vector.h"

struct PTransform
{
    PVector3 Translation;
    PQuaternion Rotation;
    PVector3 Scale = {1.0f, 1.0f, 1.0f};

    // Applies the scale, then the rotation, then the translation.
    PMatrix ToMatrix() const;

    friend bool operator==(const PTransform&, const PTransform&) = default;
};
