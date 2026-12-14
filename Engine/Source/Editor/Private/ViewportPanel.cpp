#include "ViewportPanel.h"

#include "Core/Math/Math.h"
#include "EditorActions.h"
#include "EditorSelection.h"
#include "Gui/Gui.h"
#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"

#include <imgui.h>

#include <utility>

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

void PViewportPanel::Draw(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions)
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
        DrawPicture(Engine, Selection, Actions);
    }
    else
    {
        Gizmo.Hide();
        bPressed = false;
    }

    // The right button must not move the camera during a drag.
    Engine.SetViewportHovered(bPictureHovered && !Gizmo.IsDragging());
    ImGui::End();
}

bool PViewportPanel::IsDraggingGizmo() const
{
    return Gizmo.IsDragging();
}

void PViewportPanel::DrawPicture(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions)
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

    Gizmo.DrawToolbar(Engine, PictureMin, bPictureHovered);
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
