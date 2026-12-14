#include "ViewportPanel.h"

#include "Asset/MeshData.h"
#include "Asset/ModelData.h"
#include "Core/Math/Math.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Guid.h"
#include "EditorActions.h"
#include "EditorPlay.h"
#include "EditorSelection.h"
#include "EditorWidget.h"
#include "Gui/Gui.h"
#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ViewConstants.h"

#include <imgui.h>

#include <utility>

namespace
{
// Where the ray through the pixel meets the floor, which is at Z = 0. In front of the camera if that is too far or
// nowhere.
PVector3 GetDropPosition(const PViewConstants& View, const PVector2& Pixel)
{
    constexpr float MaxDistance = 10000.0f;
    constexpr float DefaultDistance = 500.0f;

    // On the near plane.
    const PVector2 Clip = {
        Pixel.X * View.InverseViewSize.X * 2.0f - 1.0f, 1.0f - Pixel.Y * View.InverseViewSize.Y * 2.0f};
    const PVector4 Point = View.ClipToWorld.Transform({Clip.X, Clip.Y, 1.0f, 1.0f});
    const PVector3 PointPosition = PVector3(Point.X, Point.Y, Point.Z) / Point.W;
    const PVector3 Direction = (PointPosition - View.CameraPosition).GetNormalized();
    const float Distance = Direction.Z != 0.0f ? -View.CameraPosition.Z / Direction.Z : 0.0f;
    const bool bOnFloor = Distance > 0.0f && Distance <= MaxDistance;
    PVector3 Position = View.CameraPosition + Direction * (bOnFloor ? Distance : DefaultDistance);
    if (bOnFloor)
    {
        // Without the rounding error.
        Position.Z = 0.0f;
    }
    return Position;
}
}

void PViewportPanel::Initialize(PEngine& Engine, const PEditorSelection& Selection)
{
    Picker.Initialize(Engine);
    Outline.Initialize(Engine);
    Engine.GetRenderExtensions().AddPassAfter(
        PFramePass::Output,
        [this, &Engine, &Selection](PRenderGraph& Graph)
        {
            Picker.AddPasses(Engine, Graph);
            Outline.AddPasses(Engine, Selection, Graph);
        });
}

void PViewportPanel::Shutdown(PEngine& Engine)
{
    Picker.Shutdown(Engine);
}

void PViewportPanel::Draw(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PEditorPlay& Play)
{
    Picker.Update(Engine, Selection);

    // Or a drag on the picture would move a window that is not docked. The picture is also hovered while the tab of the
    // window is dragged over it, which moves the window.
    const bool bCanDragPicture = bPictureHovered && !ImGui::IsAnyItemActive();
    const ImGuiWindowFlags MoveFlag = bCanDragPicture ? ImGuiWindowFlags_NoMove : ImGuiWindowFlags_None;
    const ImVec2 WorkSize = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(WorkSize.x * 0.5f, WorkSize.y * 0.5f), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool bVisible = ImGui::Begin(
        Title, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | MoveFlag);
    ImGui::PopStyleVar();

    bPictureHovered = false;
    if (bVisible)
    {
        DrawPicture(Engine, Selection, Actions, Play);
    }
    else
    {
        CancelDrag();
    }

    // The right button must not move the camera during a drag.
    Engine.SetViewportHovered(bPictureHovered && !Gizmo.IsDragging());
    ImGui::End();
}

bool PViewportPanel::IsDraggingGizmo() const
{
    return Gizmo.IsDragging();
}

void PViewportPanel::CancelDrag()
{
    Gizmo.Hide();
    bPressed = false;
}

void PViewportPanel::DrawDropTarget(
    PEngine& Engine,
    PEditorSelection& Selection,
    PEditorActions& Actions,
    const ImVec2& PictureMin,
    int32 Width,
    int32 Height)
{
    PGuid Guid;
    const bool bModel = PEditorWidget::DropAsset(PModelData::TypeName, Guid);
    if (!bModel && !PEditorWidget::DropAsset(PMeshData::TypeName, Guid))
    {
        return;
    }
    const ImVec2 Mouse = ImGui::GetMousePos();
    const PVector3 Position = GetDropPosition(
        Engine.MakeViewConstants(Width, Height), {Mouse.x - PictureMin.x, Mouse.y - PictureMin.y});
    const PEntityHandle Entity = bModel ? Actions.PlaceModel(Engine, Guid, Position)
                                        : Actions.PlaceMesh(Engine, Guid, Position);
    if (Entity.IsValid())
    {
        Selection.Set(Entity);
    }
}

void PViewportPanel::DrawPicture(
    PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PEditorPlay& Play)
{
    // One texel for each pixel.
    const ImVec2 Available = ImGui::GetContentRegionAvail();
    const int32 Width = PMath::Max(static_cast<int32>(Available.x), 1);
    const int32 Height = PMath::Max(static_cast<int32>(Available.y), 1);
    Engine.SetViewportSize(Width, Height);
    ImGui::Image(
        Engine.GetGui().GetTextureId(Engine.GetViewportTexture()),
        ImVec2(static_cast<float>(Width), static_cast<float>(Height)));
    bPictureHovered = ImGui::IsItemHovered();
    const ImVec2 PictureMin = ImGui::GetItemRectMin();
    if (Engine.IsPlaying())
    {
        const float Thickness = ImGui::GetFontSize() * 0.15f;
        const ImVec2 Min(PictureMin.x + Thickness * 0.5f, PictureMin.y + Thickness * 0.5f);
        const ImVec2 Max(PictureMin.x + Width - Thickness * 0.5f, PictureMin.y + Height - Thickness * 0.5f);
        ImGui::GetWindowDrawList()->AddRect(Min, Max, IM_COL32(215, 80, 55, 255), 0.0f, ImDrawFlags_None, Thickness);
    }
    DrawDropTarget(Engine, Selection, Actions, PictureMin, Width, Height);

    Gizmo.DrawToolbar(Engine, PictureMin, bPictureHovered);
    ImGui::SameLine(0.0f, ImGui::GetFontSize());
    Play.DrawButton(Engine);
    const bool bCanStartDrag = bPictureHovered && !Engine.IsMouseCaptured();
    Gizmo.Draw(Engine, Selection, Actions, PictureMin, Width, Height, bCanStartDrag);

    // A button of the toolbar is an item. The picture is not.
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        bPressed = bPictureHovered && !ImGui::IsAnyItemHovered() && !Gizmo.IsHovered();
    }
    if (Engine.IsMouseCaptured())
    {
        bPressed = false;
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && std::exchange(bPressed, false))
    {
        constexpr float MaxClickDistance = 4.0f;
        const ImGuiIO& Io = ImGui::GetIO();
        if (Io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] <= MaxClickDistance * MaxClickDistance)
        {
            const ImVec2& Position = Io.MouseClickedPos[ImGuiMouseButton_Left];
            Picker.Request(
                static_cast<int32>(Position.x - PictureMin.x), static_cast<int32>(Position.y - PictureMin.y));
        }
    }
}
