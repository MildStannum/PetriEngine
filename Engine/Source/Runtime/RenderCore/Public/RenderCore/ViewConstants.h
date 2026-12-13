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

    // WorldToClip of the last frame, without its jitter.
    PMatrix PrevWorldToClip;
    PVector3 CameraPosition;
    float NearPlane = 0.0f;

    // In pixels.
    PVector2 ViewSize;
    PVector2 InverseViewSize;

    // What the jitter adds to X / W and Y / W of clip space.
    PVector2 Jitter;
    PVector2 PrevJitter;

    // Lighting is multiplied by it.
    float Exposure = 1.0f;
    PVector3 Padding;

    // ViewToWorld is the world matrix of the camera or the light. InViewToClip comes from PMatrix::MakePerspective() or
    // MakeOrthographic() with the same near plane. InViewSize is the size of the targets.
    // PrevWorldToClip is the one of this view. Set it if the view moves between frames.
    static PViewConstants Make(
        const PMatrix& ViewToWorld,
        const PMatrix& InViewToClip,
        const PVector2& InViewSize,
        float InNearPlane,
        float InExposure = 1.0f);

    // Moves the picture by less than a pixel: X to the right, Y down. Changes the matrices of this frame. Call it once.
    void AddJitter(const PVector2& Pixels);
};

static_assert(sizeof(PViewConstants) == 384);
