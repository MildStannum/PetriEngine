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

    // Lighting is multiplied by it.
    float Exposure = 1.0f;
    PVector3 Padding;

    // ViewToWorld is the world matrix of the camera or the light. InViewToClip comes from PMatrix::MakePerspective() or
    // MakeOrthographic() with the same near plane. InViewSize is the size of the targets.
    static PViewConstants Make(
        const PMatrix& ViewToWorld,
        const PMatrix& InViewToClip,
        const PVector2& InViewSize,
        float InNearPlane,
        float InExposure = 1.0f);
};

static_assert(sizeof(PViewConstants) == 304);
