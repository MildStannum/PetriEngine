#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Vector.h"

#include <DirectXMath.h>

// Moves the math types in and out of SIMD registers.
class PSimd
{
public:
    static DirectX::XMVECTOR Load(const PVector3& Vector)
    {
        return DirectX::XMVectorSet(Vector.X, Vector.Y, Vector.Z, 0.0f);
    }

    static DirectX::XMVECTOR Load(const PVector4& Vector)
    {
        return DirectX::XMVectorSet(Vector.X, Vector.Y, Vector.Z, Vector.W);
    }

    static DirectX::XMVECTOR Load(const PQuaternion& Quaternion)
    {
        return DirectX::XMVectorSet(Quaternion.X, Quaternion.Y, Quaternion.Z, Quaternion.W);
    }

    static DirectX::XMMATRIX Load(const PMatrix& Matrix)
    {
        return DirectX::XMMATRIX(&Matrix.M[0][0]);
    }

    static PVector3 XM_CALLCONV ToVector3(DirectX::FXMVECTOR Value)
    {
        DirectX::XMFLOAT3 Result;
        DirectX::XMStoreFloat3(&Result, Value);
        return {Result.x, Result.y, Result.z};
    }

    static PVector4 XM_CALLCONV ToVector4(DirectX::FXMVECTOR Value)
    {
        DirectX::XMFLOAT4 Result;
        DirectX::XMStoreFloat4(&Result, Value);
        return {Result.x, Result.y, Result.z, Result.w};
    }

    static PQuaternion XM_CALLCONV ToQuaternion(DirectX::FXMVECTOR Value)
    {
        const PVector4 Result = ToVector4(Value);
        return {Result.X, Result.Y, Result.Z, Result.W};
    }

    static PMatrix XM_CALLCONV ToMatrix(DirectX::FXMMATRIX Value)
    {
        PMatrix Result;
        for (int32 Row = 0; Row < 4; ++Row)
        {
            DirectX::XMStoreFloat4(reinterpret_cast<DirectX::XMFLOAT4*>(Result.M[Row]), Value.r[Row]);
        }
        return Result;
    }
};
