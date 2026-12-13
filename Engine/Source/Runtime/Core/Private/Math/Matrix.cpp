#include "Core/Math/Matrix.h"

#include "Core/Assert.h"
#include "Core/CoreTypes.h"
#include "Math/Simd.h"

PMatrix PMatrix::MakeTranslation(const PVector3& Translation)
{
    return PSimd::ToMatrix(DirectX::XMMatrixTranslationFromVector(PSimd::Load(Translation)));
}

PMatrix PMatrix::MakeRotation(const PQuaternion& Rotation)
{
    return PSimd::ToMatrix(DirectX::XMMatrixRotationQuaternion(PSimd::Load(Rotation)));
}

PMatrix PMatrix::MakeScale(const PVector3& Scale)
{
    return PSimd::ToMatrix(DirectX::XMMatrixScalingFromVector(PSimd::Load(Scale)));
}

PMatrix PMatrix::MakeView(const PMatrix& WorldMatrix)
{
    const PVector3 Forward = WorldMatrix.TransformDirection(PVector3::Forward).GetNormalized();
    const PVector3 Right = WorldMatrix.TransformDirection(PVector3::Right).GetNormalized();
    const PVector3 Up = WorldMatrix.TransformDirection(PVector3::Up).GetNormalized();
    const PVector3 Position = WorldMatrix.GetTranslation();

    // The axes are perpendicular, so the inverse of the rotation is its transpose.
    PMatrix Result;
    const PVector3 Axes[] = {Right, Up, Forward};
    for (int32 Column = 0; Column < 3; ++Column)
    {
        const PVector3& Axis = Axes[Column];
        Result.M[0][Column] = Axis.X;
        Result.M[1][Column] = Axis.Y;
        Result.M[2][Column] = Axis.Z;
        Result.M[3][Column] = -PVector3::Dot(Position, Axis);
    }
    return Result;
}

PMatrix PMatrix::MakePerspective(float VerticalFov, float AspectRatio, float NearPlane)
{
    PE_ASSERT(VerticalFov > 0.0f && VerticalFov < PMath::Pi);
    PE_ASSERT(AspectRatio > 0.0f && NearPlane > 0.0f);
    const float Scale = 1.0f / PMath::Tan(VerticalFov / 2.0f);
    PMatrix Result;
    Result.M[0][0] = Scale / AspectRatio;
    Result.M[1][1] = Scale;
    Result.M[2][2] = 0.0f;
    Result.M[2][3] = 1.0f;
    Result.M[3][2] = NearPlane;
    Result.M[3][3] = 0.0f;
    return Result;
}

PMatrix PMatrix::MakeOrthographic(float Width, float Height, float NearPlane, float FarPlane)
{
    PE_ASSERT(Width > 0.0f && Height > 0.0f && FarPlane > NearPlane);
    PMatrix Result;
    Result.M[0][0] = 2.0f / Width;
    Result.M[1][1] = 2.0f / Height;
    Result.M[2][2] = -1.0f / (FarPlane - NearPlane);
    Result.M[3][2] = FarPlane / (FarPlane - NearPlane);
    return Result;
}

PMatrix operator*(const PMatrix& A, const PMatrix& B)
{
    return PSimd::ToMatrix(DirectX::XMMatrixMultiply(PSimd::Load(A), PSimd::Load(B)));
}

PMatrix PMatrix::GetInverse() const
{
    // The inverse divides by the determinant, so a zero determinant gives infinity or NaN.
    const DirectX::XMMATRIX Inverse = DirectX::XMMatrixInverse(nullptr, PSimd::Load(*this));
    if (DirectX::XMMatrixIsInfinite(Inverse) || DirectX::XMMatrixIsNaN(Inverse))
    {
        return Identity;
    }
    return PSimd::ToMatrix(Inverse);
}

PMatrix PMatrix::GetTransposed() const
{
    return PSimd::ToMatrix(DirectX::XMMatrixTranspose(PSimd::Load(*this)));
}

PQuaternion PMatrix::GetRotation() const
{
    return PSimd::ToQuaternion(DirectX::XMQuaternionRotationMatrix(PSimd::Load(*this)));
}

PVector3 PMatrix::TransformPosition(const PVector3& Position) const
{
    return PSimd::ToVector3(DirectX::XMVector3Transform(PSimd::Load(Position), PSimd::Load(*this)));
}

PVector3 PMatrix::TransformDirection(const PVector3& Direction) const
{
    return PSimd::ToVector3(DirectX::XMVector3TransformNormal(PSimd::Load(Direction), PSimd::Load(*this)));
}

PVector4 PMatrix::Transform(const PVector4& Vector) const
{
    return PSimd::ToVector4(DirectX::XMVector4Transform(PSimd::Load(Vector), PSimd::Load(*this)));
}

PVector3 PMatrix::GetTranslation() const
{
    return {M[3][0], M[3][1], M[3][2]};
}

bool PMatrix::IsNearlyEqual(const PMatrix& A, const PMatrix& B, float Tolerance)
{
    for (int32 Row = 0; Row < 4; ++Row)
    {
        for (int32 Column = 0; Column < 4; ++Column)
        {
            if (!PMath::IsNearlyEqual(A.M[Row][Column], B.M[Row][Column], Tolerance))
            {
                return false;
            }
        }
    }
    return true;
}
