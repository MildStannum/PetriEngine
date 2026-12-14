#include "EditorCamera.h"

#include "Core/Math/Matrix.h"
#include "Core/Math/Quaternion.h"
#include "Launch/Engine.h"
#include "Scene/Camera.h"
#include "Scene/Scene.h"

#include <utility>

namespace
{
// nullptr if the project has no view camera.
const PCameraComponent* FindProjectCamera(PEngine& Engine)
{
    const PEntityHandle Camera = Engine.GetViewCamera();
    PScene& Scene = Engine.GetScene();
    return Scene.IsAlive(Camera) ? Scene.FindComponent<PCameraComponent>(Camera) : nullptr;
}
}

void PEditorCamera::Reset(PEngine& Engine)
{
    if (FindProjectCamera(Engine))
    {
        const PMatrix CameraToWorld = Engine.GetScene().GetWorldMatrix(Engine.GetViewCamera());
        Position = CameraToWorld.GetTranslation();
        Control.SetForward({CameraToWorld.M[0][0], CameraToWorld.M[0][1], CameraToWorld.M[0][2]});
    }
    else
    {
        Position = {-500.0f, 0.0f, 200.0f};
        Control.SetForward(-Position);
    }
}

void PEditorCamera::Visit(PEngine& Engine)
{
    if (!std::exchange(bVisiting, true))
    {
        ReturnPosition = Position;
        ReturnYaw = Control.GetYaw();
        ReturnPitch = Control.GetPitch();
    }
    Reset(Engine);
}

void PEditorCamera::Return()
{
    if (std::exchange(bVisiting, false))
    {
        Position = ReturnPosition;
        Control.SetYawPitch(ReturnYaw, ReturnPitch);
    }
}

void PEditorCamera::Update(PEngine& Engine, float DeltaSeconds)
{
    const PCameraComponent* ProjectCamera = FindProjectCamera(Engine);
    if (Engine.IsPlaying() && !Engine.IsPlayPaused() && ProjectCamera)
    {
        Engine.ClearViewOverride();
        return;
    }
    PQuaternion Rotation;
    Control.Update(Engine, Position, Rotation, DeltaSeconds);

    // The lens of the project, so that the picture is as bright as during play.
    Engine.SetViewOverride(
        PMatrix::MakeRotation(Rotation) * PMatrix::MakeTranslation(Position),
        ProjectCamera ? *ProjectCamera : PCameraComponent());
}
