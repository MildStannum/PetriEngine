#include "Launch/FreeCamera.h"

#include "Core/Platform/Input.h"
#include "Gui/Gui.h"
#include "Launch/Engine.h"
#include "Scene/Scene.h"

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
    const bool bEntityAlive = Scene.IsAlive(Entity);
    UpdateCapture(Engine, bEntityAlive);
    if (!bEntityAlive)
    {
        return;
    }

    PTransform Transform = Scene.GetTransform(Entity);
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
        Transform.Translation += Direction.GetNormalized() * (MoveSpeed * DeltaSeconds);
    }
    Transform.Rotation = MakeRotation(Yaw, Pitch);
    Scene.SetTransform(Entity, Transform);
}

void PFreeCamera::SetYawPitch(float InYaw, float InPitch)
{
    Yaw = InYaw;
    Pitch = PMath::Clamp(InPitch, -MaxPitch, MaxPitch);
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

void PFreeCamera::UpdateCapture(PEngine& Engine, bool bEntityAlive)
{
    const PInput& Input = Engine.GetInput();
    const bool bCanLook = bEntityAlive && Input.IsMouseButtonDown(PMouseButton::Right);
    if (!bLooking)
    {
        if (bCanLook && Input.WasMouseButtonPressed(PMouseButton::Right) && !Engine.GetGui().WantsMouse())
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
