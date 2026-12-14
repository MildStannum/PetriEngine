#include "SceneFileMenu.h"

#include "Core/Misc/Paths.h"
#include "Core/Platform/FileDialog.h"
#include "Core/Platform/Window.h"
#include "EditorLog.h"
#include "EditorWidget.h"
#include "Launch/Engine.h"
#include "Scene/SceneFile.h"

#include <imgui.h>

// For GetTopMostPopupModal() only.
#include <imgui_internal.h>

namespace
{
constexpr const char* QuestionTitle = "Unsaved Changes";
constexpr const char* ErrorTitle = "Error";

PString GetSceneName(const PEngine& Engine)
{
    const PPath& File = Engine.GetSceneFile();
    return File.IsEmpty() ? PString("Untitled") : File.GetFileName();
}

PPath GetDirectory(const PEngine& Engine)
{
    const PPath& File = Engine.GetSceneFile();
    return File.IsEmpty() ? PPaths::GetProjectContentDir() : File.GetParent();
}

// The file dialogs get the releases of the keys of the shortcut, so ImGui would think that they are still held.
void ReleaseKeys()
{
    ImGui::GetIO().ClearInputKeys();
}
}

void PSceneFileMenu::Initialize(PEngine& Engine)
{
    ProjectTitle = Engine.GetWindow().GetTitle();
}

void PSceneFileMenu::DrawMenu(const PEngine& Engine)
{
    if (!ImGui::BeginMenu("File"))
    {
        return;
    }
    const auto DrawItem = [this](const char* Label, const char* Shortcut, PCommand Chosen)
    {
        if (ImGui::MenuItem(Label, Shortcut))
        {
            Command = Chosen;
        }
    };
    ImGui::BeginDisabled(Engine.IsPlaying());
    DrawItem("New Scene", "Ctrl+N", PCommand::New);
    DrawItem("Open Scene...", "Ctrl+O", PCommand::Open);
    ImGui::Separator();
    DrawItem("Save Scene", "Ctrl+S", PCommand::Save);
    DrawItem("Save Scene As...", "Ctrl+Shift+S", PCommand::SaveAs);
    ImGui::EndDisabled();
    ImGui::Separator();
    DrawItem("Exit", nullptr, PCommand::Exit);
    ImGui::EndMenu();
}

void PSceneFileMenu::Update(PEngine& Engine)
{
    HandleShortcuts();
    PCommand NewCommand = Command;
    Command = PCommand::None;
    if (Engine.IsPlaying() && NewCommand != PCommand::Exit)
    {
        NewCommand = PCommand::None;
    }
    Request(Engine, NewCommand);
    DrawQuestion(Engine);
    DrawError();
    UpdateTitle(Engine);
}

void PSceneFileMenu::Open(const PPath& File)
{
    Command = PCommand::OpenFile;
    OpenedFile = File;
}

bool PSceneFileMenu::FinishTyping(PEngine& Engine) const
{
    ImGuiIO& Io = ImGui::GetIO();
    if (bExitAccepted || !Io.WantTextInput || !ImGui::IsAnyItemActive() || ImGui::GetTopMostPopupModal())
    {
        // Enter would confirm a dialog.
        return false;
    }

    // Enter finishes it. Keys that are held, such as Alt of Alt+F4, would change what it does.
    Io.ClearInputKeys();
    Io.AddKeyEvent(ImGuiKey_Enter, true);
    Io.AddKeyEvent(ImGuiKey_Enter, false);
    Engine.RequestExit();
    return true;
}

bool PSceneFileMenu::CanClose(PEngine& Engine)
{
    if (FinishTyping(Engine))
    {
        return false;
    }
    if (bExitAccepted || !Engine.IsSceneModified())
    {
        bExitAccepted = false;
        return true;
    }
    Pending = PCommand::Exit;
    bOpenQuestion = true;
    return false;
}

void PSceneFileMenu::HandleShortcuts()
{
    if (ImGui::GetIO().WantTextInput || Pending != PCommand::None || !ErrorText.IsEmpty())
    {
        return;
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N))
    {
        Command = PCommand::New;
    }
    else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O))
    {
        Command = PCommand::Open;
    }
    else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
    {
        Command = PCommand::Save;
    }
    else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S))
    {
        Command = PCommand::SaveAs;
    }
}

void PSceneFileMenu::Request(PEngine& Engine, PCommand NewCommand)
{
    const bool bReplacesScene = NewCommand == PCommand::New || NewCommand == PCommand::Open ||
                                NewCommand == PCommand::OpenFile;
    if (NewCommand == PCommand::Exit)
    {
        // CanClose() asks.
        Engine.RequestExit();
    }
    else if (Engine.IsSceneModified() && bReplacesScene)
    {
        Pending = NewCommand;
        bOpenQuestion = true;
    }
    else
    {
        Execute(Engine, NewCommand);
    }
}

bool PSceneFileMenu::Execute(PEngine& Engine, PCommand Accepted)
{
    const PFileFilter Filter = {"Petri Scene", PSceneFile::Extension};
    switch (Accepted)
    {
        case PCommand::None:
            return true;
        case PCommand::New:
            Engine.NewScene();
            return true;
        case PCommand::Open:
        {
            const PPath File = PFileDialog::Open("Open Scene", Filter, GetDirectory(Engine));
            ReleaseKeys();
            return !File.IsEmpty() && OpenFile(Engine, File);
        }
        case PCommand::OpenFile:
            return OpenFile(Engine, OpenedFile);
        case PCommand::Save:
            if (!Engine.GetSceneFile().IsEmpty())
            {
                return SaveFile(Engine, Engine.GetSceneFile());
            }
            [[fallthrough]];
        case PCommand::SaveAs:
        {
            const PPath Name(GetSceneName(Engine));
            const PPath File = PFileDialog::Save(
                "Save Scene As", Filter, GetDirectory(Engine), Name.GetStem() + PSceneFile::Extension);
            ReleaseKeys();
            return !File.IsEmpty() && SaveFile(Engine, File);
        }
        case PCommand::Exit:
            bExitAccepted = true;
            Engine.RequestExit();
            return true;
    }
    return false;
}

bool PSceneFileMenu::OpenFile(PEngine& Engine, const PPath& File)
{
    const PResult<void> Loaded = Engine.LoadScene(File);
    if (!Loaded.IsOk())
    {
        ErrorText = PString::Format("Failed to open the scene.\n{}", Loaded.GetError());
        bOpenError = true;
        PE_LOG(LogEditor, Error, "Failed to open the scene: {}", Loaded.GetError());
    }
    return Loaded.IsOk();
}

bool PSceneFileMenu::SaveFile(PEngine& Engine, const PPath& File)
{
    const PResult<void> Saved = Engine.SaveScene(File);
    if (!Saved.IsOk())
    {
        ErrorText = PString::Format("Failed to save the scene.\n{}", Saved.GetError());
        bOpenError = true;
        PE_LOG(LogEditor, Error, "Failed to save the scene: {}", Saved.GetError());
    }
    return Saved.IsOk();
}

void PSceneFileMenu::DrawQuestion(PEngine& Engine)
{
    if (bOpenQuestion)
    {
        ImGui::OpenPopup(QuestionTitle);
        bOpenQuestion = false;
    }
    if (!PEditorWidget::BeginDialog(QuestionTitle))
    {
        Pending = PCommand::None;
        return;
    }
    ImGui::Text("Save the changes to %s?", GetSceneName(Engine).CStr());
    ImGui::Spacing();
    const bool bSave = ImGui::Button("Save");
    ImGui::SameLine();
    const bool bDiscard = ImGui::Button("Don't Save");
    ImGui::SameLine();
    const bool bCancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (bSave || bDiscard || bCancel)
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();

    // The file dialogs stop the frame, so they come after the popup.
    if (bDiscard || (bSave && Execute(Engine, PCommand::Save)))
    {
        Execute(Engine, Pending);
    }
}

void PSceneFileMenu::DrawError()
{
    if (bOpenError)
    {
        ImGui::OpenPopup(ErrorTitle);
        bOpenError = false;
    }
    if (!PEditorWidget::BeginDialog(ErrorTitle))
    {
        ErrorText = PString();
        return;
    }
    ImGui::PushTextWrapPos(ImGui::GetMainViewport()->WorkSize.x * 0.5f);
    ImGui::TextUnformatted(ErrorText.CStr());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void PSceneFileMenu::UpdateTitle(PEngine& Engine)
{
    const PString Title = PString::Format(
        "{}{} - {}", GetSceneName(Engine), Engine.IsSceneModified() ? "*" : "", ProjectTitle);
    if (Engine.GetWindow().GetTitle() != Title)
    {
        Engine.GetWindow().SetTitle(Title);
    }
}
