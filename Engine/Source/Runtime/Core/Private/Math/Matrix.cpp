#include "Core/Math/Matrix.h"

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
