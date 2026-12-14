#pragma once

#include "Core/Math/Vector.h"

// A rotation. Keep it normalized.
struct PQuaternion
{
    float X = 0.0f;
    float Y = 0.0f;
    float Z = 0.0f;
    float W = 1.0f;

    static const PQuaternion Identity;

    // Axis must be normalized. A positive angle turns by the left-hand rule: around Up, Forward goes to Right.
    static PQuaternion MakeFromAxisAngle(const PVector3& Axis, float Radians);

    // A * B turns by A first and then by B, the same order as PMatrix.
    friend PQuaternion operator*(const PQuaternion& A, const PQuaternion& B);

    PQuaternion GetInverse() const;
    PQuaternion GetNormalized() const;
    PVector3 RotateVector(const PVector3& Vector) const;
    PVector3 GetForward() const;
    PVector3 GetRight() const;
    PVector3 GetUp() const;

    // Turns by an equal angle for each equal step of Alpha, from A at 0 to B at 1, on the short way.
    static PQuaternion Slerp(const PQuaternion& A, const PQuaternion& B, float Alpha);

    // True for Q and -Q, which are the same rotation.
    static bool IsNearlyEqual(const PQuaternion& A, const PQuaternion& B, float Tolerance = PMath::Tolerance);

    friend bool operator==(const PQuaternion&, const PQuaternion&) = default;
};

static_assert(sizeof(PQuaternion) == 16);

inline constexpr PQuaternion PQuaternion::Identity = {};
