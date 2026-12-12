#include "Core/Math/Transform.h"

#include "Math/Simd.h"

PMatrix PTransform::ToMatrix() const
{
    return PSimd::ToMatrix(DirectX::XMMatrixAffineTransformation(
        PSimd::Load(Scale), DirectX::XMVectorZero(), PSimd::Load(Rotation), PSimd::Load(Translation)));
}
