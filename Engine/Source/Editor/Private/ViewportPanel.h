#pragma once

#include "Core/CoreTypes.h"
#include "SelectionOutline.h"
#include "TransformGizmo.h"
#include "ViewportPicker.h"

class PEditorActions;
class PEditorSelection;
class PEngine;

// Shows the picture of the scene, where a click selects an entity.
class PViewportPanel
{
public:
    static constexpr const char* Title = "Viewport";

    // The selection must outlive the engine loop.
    void Initialize(PEngine& Engine, const PEditorSelection& Selection);
    void Shutdown(PEngine& Engine);
    void Draw(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions);

    bool IsDraggingGizmo() const;

private:
    void DrawPicture(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions);

    PViewportPicker Picker;
    PSelectionOutline Outline;
    PTransformGizmo Gizmo;

    // In the last frame.
    bool bPictureHovered = false;

    // The left button went down on the picture, and not on something over it.
    bool bPressed = false;
};
