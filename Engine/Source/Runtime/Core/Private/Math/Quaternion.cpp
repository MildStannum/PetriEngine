#include "Core/Math/Quaternion.h"

#include "Math/Simd.h"

PQuaternion PQuaternion::MakeFromAxisAngle(const PVector3& Axis, float Radians)
{
    return PSimd::ToQuaternion(DirectX::XMQuaternionRotationNormal(PSimd::Load(Axis), Radians));
}

PQuaternion operator*(const PQuaternion& A, const PQuaternion& B)
{
    return PSimd::ToQuaternion(DirectX::XMQuaternionMultiply(PSimd::Load(A), PSimd::Load(B)));
}

PQuaternion PQuaternion::GetInverse() const
{
    return PSimd::ToQuaternion(DirectX::XMQuaternionInverse(PSimd::Load(*this)));
}

PQuaternion PQuaternion::GetNormalized() const
{
    return PSimd::ToQuaternion(DirectX::XMQuaternionNormalize(PSimd::Load(*this)));
}

PVector3 PQuaternion::RotateVector(const PVector3& Vector) const
{
    return PSimd::ToVector3(DirectX::XMVector3Rotate(PSimd::Load(Vector), PSimd::Load(*this)));
}

PVector3 PQuaternion::GetForward() const
{
    return RotateVector(PVector3::Forward);
}

PVector3 PQuaternion::GetRight() const
{
    return RotateVector(PVector3::Right);
}

PVector3 PQuaternion::GetUp() const
{
    return RotateVector(PVector3::Up);
}

PQuaternion PQuaternion::Slerp(const PQuaternion& A, const PQuaternion& B, float Alpha)
{
    // DirectXMath does not normalize, which matters where it blends nearly equal rotations linearly.
    const DirectX::XMVECTOR Blended = DirectX::XMQuaternionSlerp(PSimd::Load(A), PSimd::Load(B), Alpha);
    return PSimd::ToQuaternion(DirectX::XMQuaternionNormalize(Blended));
}

bool PQuaternion::IsNearlyEqual(const PQuaternion& A, const PQuaternion& B, float Tolerance)
{
    const PVector4 Left = {A.X, A.Y, A.Z, A.W};
    const PVector4 Right = {B.X, B.Y, B.Z, B.W};
    return PVector4::IsNearlyEqual(Left, Right, Tolerance) || PVector4::IsNearlyEqual(Left, -Right, Tolerance);
}
