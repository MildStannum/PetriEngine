#include "TransformGizmo.h"

#include "Core/Math/Math.h"
#include "Core/Math/Vector.h"
#include "Core/Platform/Input.h"
#include "EditorActions.h"
#include "EditorSelection.h"
#include "Launch/Engine.h"
#include "Scene/Scene.h"

// For HoveredWindow only.
#include <imgui_internal.h>

// After imgui.h, which it needs.
#include <ImGuizmo.h>

#include <utility>

namespace
{
PVector3 GetAxis(const PMatrix& Matrix, int32 Row)
{
    return {Matrix.M[Row][0], Matrix.M[Row][1], Matrix.M[Row][2]};
}

// ImGuizmo needs a far plane, and depth that grows with the distance. It only uses them for the direction of the mouse,
// so the far plane can be anywhere.
PMatrix MakeGizmoProjection(const PMatrix& ViewToClip, float NearPlane)
{
    constexpr float FarScale = 1000.0f;
    PMatrix Projection = ViewToClip;
    Projection.M[2][2] = FarScale / (FarScale - 1.0f);
    Projection.M[3][2] = -NearPlane * Projection.M[2][2];
    return Projection;
}

// The axes of Matrix without its scale. The nearest ones that are at right angles and not mirrored, which the scale of
// a parent can cause.
PMatrix FindAxes(const PMatrix& Matrix)
{
    const PVector3 X = GetAxis(Matrix, 0).GetNormalized();
    const PVector3 Y = GetAxis(Matrix, 1);
    const PVector3 Z = PVector3::Cross(X, Y).GetNormalized();
    const PVector3 NewY = PVector3::Cross(Z, X);
    return {{{X.X, X.Y, X.Z, 0.0f}, {NewY.X, NewY.Y, NewY.Z, 0.0f}, {Z.X, Z.Y, Z.Z, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}}};
}

bool ModeButton(const char* Label, const char* Shortcut, bool bActive)
{
    if (bActive)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    const bool bPressed = ImGui::Button(Label);
    if (bActive)
    {
        ImGui::PopStyleColor();
    }
    ImGui::SetItemTooltip("%s", Shortcut);
    ImGui::SameLine();
    return bPressed;
}
}

void PTransformGizmo::DrawToolbar(const PEngine& Engine, const ImVec2& PictureMin, bool bPictureHovered)
{
    const ImVec2& Spacing = ImGui::GetStyle().ItemSpacing;
    ImGui::SetCursorScreenPos(ImVec2(PictureMin.x + Spacing.x, PictureMin.y + Spacing.x));

    // Not the keys of ImGui, which counts a key that is still held when the camera lets go of the mouse.
    const PInput& Input = Engine.GetInput();
    const bool bKeys = bPictureHovered && !Engine.IsMouseCaptured() && !ImGui::GetIO().WantTextInput &&
                       !Input.IsKeyDown(PKey::Control) && !Input.IsKeyDown(PKey::Alt) && !Input.IsKeyDown(PKey::Shift);
    PMode NewMode = Mode;
    if (ModeButton("Move", "W", Mode == PMode::Move) || (bKeys && Input.WasKeyPressed(PKey::W)))
    {
        NewMode = PMode::Move;
    }
    if (ModeButton("Rotate", "E", Mode == PMode::Rotate) || (bKeys && Input.WasKeyPressed(PKey::E)))
    {
        NewMode = PMode::Rotate;
    }
    if (ModeButton("Scale", "R", Mode == PMode::Scale) || (bKeys && Input.WasKeyPressed(PKey::R)))
    {
        NewMode = PMode::Scale;
    }
    if (!IsDragging())
    {
        Mode = NewMode;
    }

    // The scale is always along the local axes.
    ImGui::BeginDisabled(Mode == PMode::Scale);
    if (ImGui::Button(bLocalAxes || Mode == PMode::Scale ? "Local###Axes" : "World###Axes"))
    {
        bLocalAxes = !bLocalAxes;
    }
    ImGui::EndDisabled();
}

void PTransformGizmo::Draw(
    PEngine& Engine,
    const PEditorSelection& Selection,
    PEditorActions& Actions,
    const ImVec2& PictureMin,
    int32 Width,
    int32 Height,
    bool bCanStart)
{
    const PScene& Scene = Engine.GetScene();
    const PEntityHandle Entity = Selection.Get(Scene);
    if (IsDragging() && (Entity != DraggedEntity || !ImGui::IsMousePosValid()))
    {
        // The mouse has no position after the window lost the focus.
        Hide(Actions);
    }

    const PEntityHandle Camera = Engine.GetViewCamera();
    if (!Entity.IsValid() || !Scene.IsAlive(Camera) || Entity == Camera || Scene.IsDescendantOf(Camera, Entity))
    {
        // The view would follow the drag.
        Hide(Actions);
        return;
    }
    const PEntityHandle Parent = Scene.GetParent(Entity);
    const PMatrix ParentToWorld = Parent.IsValid() ? Scene.GetWorldMatrix(Parent) : PMatrix::Identity;
    const float ParentVolume = PVector3::Dot(
        PVector3::Cross(GetAxis(ParentToWorld, 0), GetAxis(ParentToWorld, 1)), GetAxis(ParentToWorld, 2));

    // Without the scale of the entity, which can be 0 or negative.
    PTransform Transform = Scene.GetTransform(Entity);
    Transform.Scale = PVector3::One;
    const PMatrix UnscaledToWorld = Transform.ToMatrix() * ParentToWorld;

    // ImGuizmo turns axes that are mirrored against the mouse.
    const PMatrix Model = FindAxes(UnscaledToWorld) * PMatrix::MakeTranslation(UnscaledToWorld.GetTranslation());
    const PViewConstants View = Engine.MakeViewConstants(Width, Height);
    const bool bInFront = View.WorldToView.TransformPosition(Model.GetTranslation()).Z > View.NearPlane;
    const bool bHasAxes = ParentVolume != 0.0f && GetAxis(Model, 2) != PVector3::Zero;
    if (!bHasAxes || (!bInFront && !IsDragging()))
    {
        Hide(Actions);
        return;
    }

    const PMatrix Projection = MakeGizmoProjection(View.ViewToClip, View.NearPlane);
    const ImGuizmo::OPERATION Operation = Mode == PMode::Move     ? ImGuizmo::TRANSLATE
                                          : Mode == PMode::Rotate ? ImGuizmo::ROTATE
                                                                  : ImGuizmo::SCALE;
    ImGuizmo::Enable(true);
    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(PictureMin.x, PictureMin.y, static_cast<float>(Width), static_cast<float>(Height));

    // ImGuizmo does nothing while another window is hovered. A drag that left the viewport would not end, and ImGuizmo
    // does not know when it must not start one. No window at all would not stop it.
    ImGuiContext& Context = *ImGui::GetCurrentContext();
    ImGuiWindow* const HoveredWindow = Context.HoveredWindow;
    if (IsDragging())
    {
        Context.HoveredWindow = Context.CurrentWindow;
    }
    else if (!bCanStart)
    {
        Context.HoveredWindow = Context.Windows.front();
    }
    PMatrix Result = Model;
    const bool bChanged = ImGuizmo::Manipulate(
        &View.WorldToView.M[0][0],
        &Projection.M[0][0],
        Operation,
        bLocalAxes ? ImGuizmo::LOCAL : ImGuizmo::WORLD,
        &Result.M[0][0]);
    Context.HoveredWindow = HoveredWindow;

    const bool bUsing = ImGuizmo::IsUsing();
    bHovered = bUsing || ImGuizmo::IsOver();
    if (bUsing && !IsDragging())
    {
        DraggedEntity = Entity;
        StartTransform = Scene.GetTransform(Entity);
        Actions.BeginEdit();
    }
    if (bChanged && IsDragging())
    {
        Apply(Engine, Actions, Model, Result, ParentToWorld);
    }
    if (!bUsing && IsDragging())
    {
        DraggedEntity = PEntityHandle();
        Actions.EndEdit();
    }
}

void PTransformGizmo::Hide(PEditorActions& Actions)
{
    // Also ends a drag.
    ImGuizmo::Enable(false);
    bHovered = false;
    if (IsDragging())
    {
        DraggedEntity = PEntityHandle();
        Actions.EndEdit();
    }
}

bool PTransformGizmo::IsDragging() const
{
    return DraggedEntity.IsValid();
}

bool PTransformGizmo::IsHovered() const
{
    return bHovered;
}

void PTransformGizmo::Apply(
    PEngine& Engine,
    PEditorActions& Actions,
    const PMatrix& Model,
    const PMatrix& Result,
    const PMatrix& ParentToWorld) const
{
    if (Result == Model)
    {
        return;
    }
    const PMatrix WorldToParent = ParentToWorld.GetInverse();
    PTransform Transform = Engine.GetScene().GetTransform(DraggedEntity);
    switch (Mode)
    {
        case PMode::Move:
            // Rounding errors of a press without a move.
            if (PVector3::IsNearlyEqual(Result.GetTranslation(), Model.GetTranslation()))
            {
                return;
            }
            Transform.Translation = WorldToParent.TransformPosition(Result.GetTranslation());
            break;
        case PMode::Rotate:
        {
            const PMatrix Turn = Model.GetInverse() * Result;
            const PMatrix UnscaledToWorld = PMatrix::MakeRotation(Transform.Rotation) *
                                            PMatrix::MakeTranslation(Transform.Translation) * ParentToWorld;
            Transform.Rotation = FindAxes(UnscaledToWorld * Turn * WorldToParent).GetRotation().GetNormalized();
            break;
        }
        case PMode::Scale:
        {
            // Since the start of the drag. The axes of Model have the length 1.
            const auto GetRatio = [&](int32 Row)
            {
                const float Ratio = GetAxis(Result, Row).GetLength();
                return PMath::IsNearlyEqual(Ratio, 1.0f) ? 1.0f : Ratio;
            };
            Transform.Scale = StartTransform.Scale * PVector3(GetRatio(0), GetRatio(1), GetRatio(2));
            break;
        }
    }
    if (Transform != Engine.GetScene().GetTransform(DraggedEntity))
    {
        Actions.SetTransform(Engine, DraggedEntity, Transform);
    }
}
