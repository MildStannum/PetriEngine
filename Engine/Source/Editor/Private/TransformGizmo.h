#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Transform.h"
#include "Scene/Entity.h"

#include <imgui.h>

class PEditorActions;
class PEditorSelection;
class PEngine;

// Moves, turns and scales the selected entity with the mouse, over the picture of the viewport.
class PTransformGizmo
{
public:
    // The buttons that choose what the gizmo does. Also W, E and R while the mouse is over the picture.
    void DrawToolbar(const PEngine& Engine, const ImVec2& PictureMin, bool bPictureHovered);

    // Call it in the window that shows the picture, after DrawToolbar(). No drag starts without bCanStart.
    void Draw(
        PEngine& Engine,
        const PEditorSelection& Selection,
        PEditorActions& Actions,
        const ImVec2& PictureMin,
        int32 Width,
        int32 Height,
        bool bCanStart);

    // Call it instead of Draw() if the picture is not shown.
    void Hide(PEditorActions& Actions);

    bool IsDragging() const;

    // Whether a click belongs to the gizmo. Also true during a drag.
    bool IsHovered() const;

private:
    enum class PMode : uint8
    {
        Move,
        Rotate,
        Scale,
    };

    // Model is what ImGuizmo got for the entity, and Result is what it made of it.
    void Apply(
        PEngine& Engine,
        PEditorActions& Actions,
        const PMatrix& Model,
        const PMatrix& Result,
        const PMatrix& ParentToWorld) const;

    PMode Mode = PMode::Move;
    bool bLocalAxes = false;

    // Invalid without a drag.
    PEntityHandle DraggedEntity;
    PTransform StartTransform;
    bool bHovered = false;
};
