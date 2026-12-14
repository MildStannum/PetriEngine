#include "Launch/FreeCamera.h"

#include "Core/Platform/Input.h"
#include "Launch/Engine.h"
#include "Scene/Scene.h"

#include <cmath>

namespace
{
// 1, -1, or 0 for both or neither.
float GetAxis(const PInput& Input, PKey Positive, PKey Negative)
{
    return static_cast<float>(Input.IsKeyDown(Positive)) - static_cast<float>(Input.IsKeyDown(Negative));
}
}

void PFreeCamera::Update(PEngine& Engine, PEntityHandle Entity, float DeltaSeconds)
{
    PScene& Scene = Engine.GetScene();
    if (!Scene.IsAlive(Entity))
    {
        UpdateCapture(Engine, false);
        return;
    }
    PTransform Transform = Scene.GetTransform(Entity);
    Update(Engine, Transform.Translation, Transform.Rotation, DeltaSeconds);
    Scene.SetTransform(Entity, Transform);
}

void PFreeCamera::Update(PEngine& Engine, PVector3& Position, PQuaternion& OutRotation, float DeltaSeconds)
{
    UpdateCapture(Engine, true);
    if (bLooking)
    {
        const PInput& Input = Engine.GetInput();
        const PVector2 MouseDelta = Input.GetMouseDelta();
        SetYawPitch(Yaw + MouseDelta.X * LookSpeed, Pitch - MouseDelta.Y * LookSpeed);
        SetMoveSpeed(MoveSpeed * PMath::Pow(SpeedStep, Input.GetWheelDelta()));

        const PQuaternion Rotation = MakeRotation(Yaw, Pitch);
        const PVector3 Direction = Rotation.GetForward() * GetAxis(Input, PKey::W, PKey::S) +
                                   Rotation.GetRight() * GetAxis(Input, PKey::D, PKey::A) +
                                   PVector3::Up * GetAxis(Input, PKey::E, PKey::Q);
        Position += Direction.GetNormalized() * (MoveSpeed * DeltaSeconds);
    }
    OutRotation = MakeRotation(Yaw, Pitch);
}

void PFreeCamera::SetYawPitch(float InYaw, float InPitch)
{
    Yaw = InYaw;
    Pitch = PMath::Clamp(InPitch, -MaxPitch, MaxPitch);
}

void PFreeCamera::SetForward(const PVector3& Forward)
{
    SetYawPitch(std::atan2(Forward.Y, Forward.X), std::atan2(Forward.Z, std::hypot(Forward.X, Forward.Y)));
}

float PFreeCamera::GetYaw() const
{
    return Yaw;
}

float PFreeCamera::GetPitch() const
{
    return Pitch;
}

float PFreeCamera::GetMoveSpeed() const
{
    return MoveSpeed;
}

void PFreeCamera::SetMoveSpeed(float InMoveSpeed)
{
    MoveSpeed = PMath::Clamp(InMoveSpeed, MinMoveSpeed, MaxMoveSpeed);
}

PQuaternion PFreeCamera::MakeRotation(float Yaw, float Pitch)
{
    // Pitch first, or the horizon tilts. A positive angle around Right would turn Forward down.
    return PQuaternion::MakeFromAxisAngle(PVector3::Right, -Pitch) * PQuaternion::MakeFromAxisAngle(PVector3::Up, Yaw);
}

void PFreeCamera::UpdateCapture(PEngine& Engine, bool bCanMove)
{
    const PInput& Input = Engine.GetInput();
    const bool bCanLook = bCanMove && Input.IsMouseButtonDown(PMouseButton::Right);
    if (!bLooking)
    {
        if (bCanLook && Input.WasMouseButtonPressed(PMouseButton::Right) && Engine.IsViewHovered())
        {
            Engine.SetMouseCaptured(true);
            bLooking = true;
        }
    }
    else if (!bCanLook || !Engine.IsMouseCaptured())
    {
        Engine.SetMouseCaptured(false);
        bLooking = false;
    }
}
