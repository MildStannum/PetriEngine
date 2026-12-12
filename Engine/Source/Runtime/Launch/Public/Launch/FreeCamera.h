#pragma once

#include "Core/Math/Quaternion.h"
#include "Scene/Entity.h"

class PEngine;

// Moves an entity like the viewport camera of an editor: hold the right mouse button to look around,
// W/S/A/D to move, E/Q to go up and down, and the wheel to change the speed.
class PFreeCamera
{
public:
    // Radians per count of the mouse.
    static constexpr float LookSpeed = 0.0025f;

    // In cm per second.
    static constexpr float DefaultMoveSpeed = 300.0f;
    static constexpr float MinMoveSpeed = 10.0f;
    static constexpr float MaxMoveSpeed = 100000.0f;

    // The speed is multiplied by this per notch of the wheel.
    static constexpr float SpeedStep = 1.25f;

    // 89 degrees.
    static constexpr float MaxPitch = 1.5533430f;

    // Call every frame from PApplication::Update(). Does nothing if Entity is not alive.
    // Replaces the rotation of Entity, so call SetYawPitch() first if it is already turned.
    void Update(PEngine& Engine, PEntityHandle Entity, float DeltaSeconds);

    // Yaw turns around Up, from Forward to Right. Pitch is positive when looking up.
    void SetYawPitch(float InYaw, float InPitch);
    float GetYaw() const;
    float GetPitch() const;

    // In cm per second.
    float GetMoveSpeed() const;
    void SetMoveSpeed(float InMoveSpeed);

    static PQuaternion MakeRotation(float Yaw, float Pitch);

private:
    void UpdateCapture(PEngine& Engine, bool bEntityAlive);

    float Yaw = 0.0f;
    float Pitch = 0.0f;
    float MoveSpeed = DefaultMoveSpeed;

    // This camera captured the mouse.
    bool bLooking = false;
};
