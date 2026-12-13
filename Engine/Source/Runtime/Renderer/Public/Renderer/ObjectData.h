#pragma once

#include "Core/Math/Matrix.h"

// What the shaders read for an object. Matches PObjectData in ObjectData.hlsl.
struct PObjectData
{
    PMatrix ObjectToWorld;

    // The inverse transpose of the upper 3x3 of ObjectToWorld, for normals. Does not keep their length.
    PMatrix NormalToWorld;

    // Of the last frame.
    PMatrix PrevObjectToWorld;

    // PrevObjectToWorld is ObjectToWorld. Set it if the object was drawn in the last frame.
    static PObjectData Make(const PMatrix& ObjectToWorld);

    // True if the object flips the winding of its triangles.
    static bool IsMirrored(const PMatrix& ObjectToWorld);
};
