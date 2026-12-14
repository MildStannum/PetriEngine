#pragma once

#include "Core/CoreTypes.h"
#include "SelectionOutline.h"
#include "TransformGizmo.h"
#include "ViewportPicker.h"

struct ImVec2;
class PEditorActions;
class PEditorPlay;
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
    void Draw(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PEditorPlay& Play);

    bool IsDraggingGizmo() const;
    void CancelDrag();

private:
    // Makes the last item, which is the picture, a place to drop models and meshes on.
    void DrawDropTarget(
        PEngine& Engine,
        PEditorSelection& Selection,
        PEditorActions& Actions,
        const ImVec2& PictureMin,
        int32 Width,
        int32 Height);
    void DrawPicture(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PEditorPlay& Play);

    PViewportPicker Picker;
    PSelectionOutline Outline;
    PTransformGizmo Gizmo;

    // In the last frame.
    bool bPictureHovered = false;

    // The left button went down on the picture, and not on something over it.
    bool bPressed = false;
};
