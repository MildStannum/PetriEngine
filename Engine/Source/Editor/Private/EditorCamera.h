#pragma once

#include "Core/Math/Vector.h"
#include "Launch/FreeCamera.h"

class PEngine;

// What the viewport is seen from while the time stands still. It is not in the scene.
class PEditorCamera
{
public:
    // Goes to the view camera of the project, or to a place that sees the origin if there is none.
    void Reset(PEngine& Engine);

    // Reset() that Return() undoes. Return() goes to the place before the first call since the last Return(), and does
    // nothing without a call.
    void Visit(PEngine& Engine);
    void Return();

    // Moves with the mouse and the keys of PFreeCamera, and sets the view. During play that is not paused, the view is
    // the one of the project if it has a camera.
    void Update(PEngine& Engine, float DeltaSeconds);

private:
    PFreeCamera Control;
    PVector3 Position;

    // Only if bVisiting.
    PVector3 ReturnPosition;
    float ReturnYaw = 0.0f;
    float ReturnPitch = 0.0f;
    bool bVisiting = false;
};
