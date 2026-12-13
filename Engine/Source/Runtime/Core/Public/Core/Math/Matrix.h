#pragma once

#include "Core/Math/Quaternion.h"
#include "Core/Math/Vector.h"

// Row-major, for row vectors: a position is transformed as Position * Matrix, and the translation is in M[3].
// Shaders get it without a transpose.
struct PMatrix
{
    float M[4][4] = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    };

    static const PMatrix Identity;

    static PMatrix MakeTranslation(const PVector3& Translation);
    static PMatrix MakeRotation(const PQuaternion& Rotation);
    static PMatrix MakeScale(const PVector3& Scale);

    // World space to view space, from the world matrix of the camera. View space is X right, Y up, Z forward.
    // The scale of WorldMatrix is ignored.
    static PMatrix MakeView(const PMatrix& WorldMatrix);

    // View space to clip space. Reverse-Z without a far plane: depth is NearPlane / Z, 1 at the near plane.
    // AspectRatio is width / height.
    static PMatrix MakePerspective(float VerticalFov, float AspectRatio, float NearPlane);

    // The same for a box of Width and Height around the Z axis. Depth goes from 1 at the near plane to 0 at the far
    // plane. NearPlane can be negative.
    static PMatrix MakeOrthographic(float Width, float Height, float NearPlane, float FarPlane);

    // A * B applies A first and then B.
    friend PMatrix operator*(const PMatrix& A, const PMatrix& B);

    // Identity if the matrix has no inverse.
    PMatrix GetInverse() const;
    PMatrix GetTransposed() const;

    // The matrix must not have a scale or a mirror.
    PQuaternion GetRotation() const;

    // With W = 1.
    PVector3 TransformPosition(const PVector3& Position) const;

    // With W = 0, so the translation is ignored.
    PVector3 TransformDirection(const PVector3& Direction) const;
    PVector4 Transform(const PVector4& Vector) const;
    PVector3 GetTranslation() const;
    static bool IsNearlyEqual(const PMatrix& A, const PMatrix& B, float Tolerance = PMath::Tolerance);

    friend bool operator==(const PMatrix&, const PMatrix&) = default;
};

static_assert(sizeof(PMatrix) == 64);

inline constexpr PMatrix PMatrix::Identity = {};
