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

    // Moves with the mouse and the keys of PFreeCamera, and sets the view. During play that is not paused, the view is
    // the one of the project if it has a camera.
    void Update(PEngine& Engine, float DeltaSeconds);

private:
    PFreeCamera Control;
    PVector3 Position;
};
