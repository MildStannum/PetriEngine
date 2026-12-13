#include "OutlinerPanel.h"

#include "Core/Containers/Array.h"
#include "EditorActions.h"
#include "EditorSelection.h"
#include "EditorWidget.h"
#include "Launch/Engine.h"
#include "Scene/Scene.h"

#include <imgui.h>

// For NavJustMovedToId and SetFocusID() only.
#include <imgui_internal.h>

#include <algorithm>

namespace
{
constexpr const char* MenuName = "EntityMenu";
constexpr const char* PayloadType = "Entity";

// Whether an arrow key moved to the last item in this frame.
bool IsItemReachedByKey()
{
    const ImGuiContext& Context = *ImGui::GetCurrentContext();
    return Context.NavJustMovedToId == ImGui::GetItemID() && !Context.NavJustMovedToIsInit;
}

// Call for the last item. Returns true if it should be selected.
bool OpenMenuOnItemClick()
{
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        // A left click does this too. It ends the edit in another panel before the selection changes, and the arrow
        // keys go on from the item.
        ImGui::SetWindowFocus();
        ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
    }

    // The menu opens on release, and can open on another item than the one that was pressed.
    return ImGui::OpenPopupOnItemClick(MenuName);
}
}

void POutlinerPanel::Draw(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, bool& bOpen)
{
    const ImVec2 WorkPos = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 WorkSize = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowPos(ImVec2(WorkPos.x + WorkSize.x * 0.7f, WorkPos.y), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(WorkSize.x * 0.25f, WorkSize.y * 0.4f), ImGuiCond_FirstUseEver);
    bRenameDrawn = false;
    if (ImGui::Begin(Title, &bOpen))
    {
        DrawTree(Engine, Selection, Actions);
    }
    if (!bRenameDrawn)
    {
        // An ancestor was closed, or the entity is gone.
        FinishRename(Engine, Actions);
    }
    DrawMenu(Engine, Selection, Actions);
    HandleShortcuts(Engine, Selection, Actions);
    ImGui::End();
}

void POutlinerPanel::DrawTree(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions)
{
    DroppedEntity = PEntityHandle();
    if (!Engine.GetScene().IsAlive(RevealedEntity))
    {
        RevealedEntity = PEntityHandle();
    }
    for (const PEntityHandle Entity : Engine.GetScene().GetRootEntities())
    {
        DrawEntity(Engine, Selection, Actions, Entity);
    }
    RevealedEntity = PEntityHandle();

    // The rest of the window.
    const ImVec2 Available = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton(
        "Empty",
        ImVec2(std::max(Available.x, 1.0f), std::max(Available.y, ImGui::GetFrameHeight())),
        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool bMenuOpened = OpenMenuOnItemClick();
    if (bMenuOpened || ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        Selection.Set(PEntityHandle());
    }
    DrawDropTarget(Engine, Actions, PEntityHandle());

    if (DroppedEntity.IsValid())
    {
        Actions.SetParent(Engine, DroppedEntity, DropParent);
        Selection.Set(DroppedEntity);
        RevealedEntity = DroppedEntity;
    }
}

void POutlinerPanel::DrawEntity(
    PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PEntityHandle Entity)
{
    const PScene& Scene = Engine.GetScene();
    const PArray<PEntityHandle>& Children = Scene.GetChildren(Entity);
    const PString& Name = Scene.GetName(Entity);
    const bool bRenamed = Entity == RenamedEntity;

    // No push, so that the IDs do not depend on the parent and nodes stay open when they move.
    ImGuiTreeNodeFlags Flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    Flags |= bRenamed ? ImGuiTreeNodeFlags_AllowOverlap : ImGuiTreeNodeFlags_SpanAvailWidth;
    if (Children.IsEmpty())
    {
        Flags |= ImGuiTreeNodeFlags_Leaf;
    }
    if (Entity == Selection.Get(Scene))
    {
        Flags |= ImGuiTreeNodeFlags_Selected;
    }
    if (RevealedEntity.IsValid() && Scene.IsDescendantOf(RevealedEntity, Entity))
    {
        ImGui::SetNextItemOpen(true);
    }

    ImGui::PushID(static_cast<int>(Entity.Index));
    const char* Label = Name.IsEmpty() ? "(unnamed)" : Name.CStr();
    const bool bTransient = Scene.IsTransient(Entity);
    if (bTransient)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    }
    const bool bNodeOpen = ImGui::TreeNodeEx("Entity", Flags, "%s", bRenamed ? "" : Label);
    if (bTransient)
    {
        ImGui::PopStyleColor();
    }
    if (Entity == RevealedEntity && !ImGui::IsItemVisible())
    {
        ImGui::SetScrollHereY();
    }
    if (bRenamed)
    {
        DrawRenameField(Engine, Actions);
    }
    else
    {
        const bool bLeftClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen();
        if (bLeftClicked || ImGui::IsItemClicked(ImGuiMouseButton_Right) || IsItemReachedByKey())
        {
            Selection.Set(Entity);
        }
        if (ImGui::BeginDragDropSource())
        {
            ImGui::SetDragDropPayload(PayloadType, &Entity, sizeof(Entity));
            ImGui::TextUnformatted(Label);
            ImGui::EndDragDropSource();
        }
        DrawDropTarget(Engine, Actions, Entity);
    }
    ImGui::PopID();

    // Outside of PushID(), because the popup belongs to the window.
    if (!bRenamed && OpenMenuOnItemClick())
    {
        Selection.Set(Entity);
    }

    if (bNodeOpen && !Children.IsEmpty())
    {
        ImGui::Indent(ImGui::GetTreeNodeToLabelSpacing());
        for (const PEntityHandle Child : Children)
        {
            DrawEntity(Engine, Selection, Actions, Child);
        }
        ImGui::Unindent(ImGui::GetTreeNodeToLabelSpacing());
    }
}

void POutlinerPanel::DrawRenameField(PEngine& Engine, PEditorActions& Actions)
{
    bRenameDrawn = true;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    if (bFocusRename)
    {
        ImGui::SetKeyboardFocusHere();
        bFocusRename = false;
    }
    PEditorWidget::TextField("##Name", NewName, ImGuiInputTextFlags_AutoSelectAll);

    // Escape puts the old text back first.
    if (ImGui::IsItemDeactivated())
    {
        FinishRename(Engine, Actions);
    }
}

void POutlinerPanel::DrawDropTarget(PEngine& Engine, const PEditorActions& Actions, PEntityHandle NewParent)
{
    if (!ImGui::BeginDragDropTarget())
    {
        return;
    }

    // Accepting the payload highlights the target, so the check comes first.
    const ImGuiPayload* Payload = ImGui::GetDragDropPayload();
    if (Payload && Payload->IsDataType(PayloadType))
    {
        const PEntityHandle Entity = *static_cast<const PEntityHandle*>(Payload->Data);
        if (Actions.CanSetParent(Engine, Entity, NewParent) && ImGui::AcceptDragDropPayload(PayloadType))
        {
            DroppedEntity = Entity;
            DropParent = NewParent;
        }
    }
    ImGui::EndDragDropTarget();
}

void POutlinerPanel::DrawMenu(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions)
{
    if (!ImGui::BeginPopup(MenuName))
    {
        return;
    }
    const PEntityHandle Entity = Selection.Get(Engine.GetScene());
    const bool bSelected = Entity.IsValid();
    if (ImGui::MenuItem("Create Empty", nullptr, false, Actions.CanCreateEntity(Engine, Entity)))
    {
        const PEntityHandle NewEntity = Actions.CreateEntity(Engine, Entity);
        Selection.Set(NewEntity);
        RevealedEntity = NewEntity;
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Rename", "F2", false, bSelected))
    {
        BeginRename(Engine, Entity);
    }
    if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, bSelected && Actions.CanDuplicateEntity(Engine, Entity)))
    {
        Duplicate(Engine, Selection, Actions, Entity);
    }
    if (ImGui::MenuItem("Delete", "Delete", false, bSelected && Actions.CanDestroyEntity(Engine, Entity)))
    {
        Actions.DestroyEntity(Engine, Entity);
    }
    ImGui::EndPopup();
}

void POutlinerPanel::HandleShortcuts(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions)
{
    const PEntityHandle Entity = Selection.Get(Engine.GetScene());
    if (!Entity.IsValid() || RenamedEntity.IsValid() || !ImGui::IsWindowFocused())
    {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
    {
        BeginRename(Engine, Entity);
    }
    else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D) && Actions.CanDuplicateEntity(Engine, Entity))
    {
        Duplicate(Engine, Selection, Actions, Entity);
    }
    else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && Actions.CanDestroyEntity(Engine, Entity))
    {
        Actions.DestroyEntity(Engine, Entity);
    }
}

void POutlinerPanel::BeginRename(PEngine& Engine, PEntityHandle Entity)
{
    RenamedEntity = Entity;
    NewName = Engine.GetScene().GetName(Entity);
    bFocusRename = true;
    RevealedEntity = Entity;
}

void POutlinerPanel::FinishRename(PEngine& Engine, PEditorActions& Actions)
{
    const PScene& Scene = Engine.GetScene();
    if (Scene.IsAlive(RenamedEntity) && NewName != Scene.GetName(RenamedEntity))
    {
        Actions.SetName(Engine, RenamedEntity, NewName);
    }
    RenamedEntity = PEntityHandle();
}

void POutlinerPanel::Duplicate(
    PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PEntityHandle Entity)
{
    const PEntityHandle NewEntity = Actions.DuplicateEntity(Engine, Entity);
    Selection.Set(NewEntity);
    RevealedEntity = NewEntity;
}
