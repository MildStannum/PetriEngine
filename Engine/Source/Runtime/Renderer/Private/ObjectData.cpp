#include "Renderer/ObjectData.h"

#include "Core/CoreTypes.h"
#include "Core/Math/Vector.h"

PObjectData PObjectData::Make(const PMatrix& ObjectToWorld)
{
    PMatrix Linear = ObjectToWorld;
    for (int32 Column = 0; Column < 3; ++Column)
    {
        Linear.M[3][Column] = 0.0f;
    }
    return {ObjectToWorld, Linear.GetInverse().GetTransposed(), ObjectToWorld};
}

bool PObjectData::IsMirrored(const PMatrix& ObjectToWorld)
{
    const PVector3 X = ObjectToWorld.TransformDirection({1.0f, 0.0f, 0.0f});
    const PVector3 Y = ObjectToWorld.TransformDirection({0.0f, 1.0f, 0.0f});
    const PVector3 Z = ObjectToWorld.TransformDirection({0.0f, 0.0f, 1.0f});
    return PVector3::Dot(PVector3::Cross(X, Y), Z) < 0.0f;
}
