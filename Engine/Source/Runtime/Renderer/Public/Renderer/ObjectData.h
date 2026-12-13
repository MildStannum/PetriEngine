#pragma once

#include "Core/Math/Matrix.h"

// What the shaders read for an object. Matches PObjectData in ObjectData.hlsl.
struct PObjectData
{
    PMatrix ObjectToWorld;

    // The inverse transpose of the upper 3x3 of ObjectToWorld, for normals. Does not keep their length.
    PMatrix NormalToWorld;

    static PObjectData Make(const PMatrix& ObjectToWorld);

    // True if the object flips the winding of its triangles.
    static bool IsMirrored(const PMatrix& ObjectToWorld);
};
