#pragma once

#include "Core/Math/Matrix.h"
#include "Core/Math/Vector.h"

// Matches PViewConstants in ViewConstants.hlsl.
struct PViewConstants
{
    PMatrix WorldToView;
    PMatrix ViewToClip;
    PMatrix WorldToClip;
    PMatrix ClipToWorld;
    PVector3 CameraPosition;
    float NearPlane = 0.0f;

    // In pixels.
    PVector2 ViewSize;
    PVector2 InverseViewSize;
};

static_assert(sizeof(PViewConstants) == 288);
