#include "EditMenu.h"

#include "Core/Containers/String.h"
#include "EditorHistory.h"
#include "EditorSelection.h"
#include "Launch/Engine.h"

#include <imgui.h>

// For GetTopMostPopupModal() only.
#include <imgui_internal.h>

#include <utility>

void PEditMenu::DrawMenu(const PEngine& Engine, const PEditorHistory& History)
{
    if (!ImGui::BeginMenu("Edit"))
    {
        return;
    }
    const auto DrawItem = [](const char* Label, const char* Shortcut, const PString* Name)
    {
        const PString Text = Name ? PString::Format("{} {}", Label, *Name) : PString(Label);
        return ImGui::MenuItem(Text.CStr(), Shortcut, false, Name != nullptr);
    };
    ImGui::BeginDisabled(Engine.IsPlaying());
    bUndo |= DrawItem("Undo", "Ctrl+Z", History.GetUndoName());
    bRedo |= DrawItem("Redo", "Ctrl+Y", History.GetRedoName());
    ImGui::EndDisabled();
    ImGui::EndMenu();
}

bool PEditMenu::Update(PEngine& Engine, PEditorHistory& History, PEditorSelection& Selection)
{
    HandleShortcuts();
    const bool bUndoNow = std::exchange(bUndo, false);
    const bool bRedoNow = std::exchange(bRedo, false);
    if (Engine.IsPlaying() || (!bUndoNow && !bRedoNow))
    {
        return false;
    }
    const PEditorHistory::PStepResult Result = bUndoNow ? History.Undo(Engine) : History.Redo(Engine);
    if (Result.Entity.IsValid())
    {
        Selection.Set(Result.Entity);
    }
    return Result.bEntitiesChanged;
}

void PEditMenu::HandleShortcuts()
{
    // Not in the middle of an edit.
    if (ImGui::IsAnyItemActive() || ImGui::GetIO().WantTextInput || ImGui::GetTopMostPopupModal())
    {
        return;
    }
    bUndo |= ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z);
    bRedo |= ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) ||
             ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z);
}
