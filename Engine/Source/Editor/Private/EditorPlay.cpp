#include "EditorPlay.h"

#include "Core/Platform/Input.h"
#include "EditorCamera.h"
#include "EditorHistory.h"
#include "EditorSelection.h"
#include "Launch/Engine.h"
#include "Scene/Scene.h"

#include <imgui.h>

// For ClearActiveID() only.
#include <imgui_internal.h>

#include <utility>

PEditorPlay::PEditorPlay() = default;

PEditorPlay::~PEditorPlay() = default;

void PEditorPlay::DrawButtons(const PEngine& Engine)
{
    const bool bPlaying = Engine.IsPlaying();
    if (bPlaying)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(190, 60, 40, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(215, 80, 55, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(160, 45, 30, 255));
    }
    if (ImGui::Button(bPlaying ? "Stop###Play" : "Play###Play"))
    {
        Request = PPlayRequest::Toggle;
    }
    if (bPlaying)
    {
        ImGui::PopStyleColor(3);
    }
    ImGui::SetItemTooltip("%s", bPlaying ? "Esc" : "Alt+P");
    ImGui::SameLine();
    ImGui::BeginDisabled(!bPlaying);
    if (ImGui::Button(Engine.IsPlayPaused() ? "Resume###Pause" : "Pause###Pause"))
    {
        Request = PPlayRequest::TogglePause;
    }
    ImGui::EndDisabled();
}

void PEditorPlay::SetRequest(PPlayRequest InRequest)
{
    Request = InRequest;
}

void PEditorPlay::HandleShortcuts(const PEngine& Engine)
{
    if (bPopupOpen || ImGui::IsAnyItemActive() || ImGui::GetIO().WantTextInput)
    {
        return;
    }

    // Not the keys of ImGui, which gets none while the project has the mouse.
    const PInput& Input = Engine.GetInput();
    bool bToggle = false;
    if (Engine.IsPlaying())
    {
        bToggle = Input.WasKeyPressed(PKey::Escape);
    }
    else if (!Engine.IsMouseCaptured())
    {
        bToggle = Input.WasKeyPressed(PKey::P) && Input.IsKeyDown(PKey::Alt) && !Input.IsKeyDown(PKey::Control) &&
                  !Input.IsKeyDown(PKey::Shift);
    }
    if (bToggle)
    {
        Request = PPlayRequest::Toggle;
    }
}

PPlayRequest PEditorPlay::ConsumeRequest()
{
    return std::exchange(Request, PPlayRequest::None);
}

void PEditorPlay::Start(PEngine& Engine, PEditorHistory& History)
{
    History.CloseEdit(Engine);
    SavedScene = PUniquePtr<PScene>::Make();
    SavedScene->CopyFrom(Engine.GetScene());
    SavedFile = Engine.GetSceneFile();
    bSavedModified = Engine.IsSceneModified();
    SavedCamera = Engine.GetViewCamera();
    Engine.SetMouseCaptured(false);
    Engine.SetPlaying(true);
}

void PEditorPlay::Stop(PEngine& Engine, PEditorSelection& Selection, PEditorCamera& Camera)
{
    // A drag that goes on would change the scene that comes back.
    ImGui::ClearActiveID();
    Request = PPlayRequest::None;
    Engine.SetMouseCaptured(false);
    Engine.SetPlaying(false);
    Camera.Return();

    // First, as RestoreScene() lets the project set another.
    Engine.SetViewCamera(SavedCamera);
    Engine.RestoreScene(*SavedScene, SavedFile, bSavedModified);
    SavedScene.Reset();
    Selection.Set(Selection.Get(Engine.GetScene()));
}

void PEditorPlay::SetPaused(PEngine& Engine, PEditorCamera& Camera, bool bPaused)
{
    if (bPaused)
    {
        Engine.SetMouseCaptured(false);

        // Without a camera of the project, the view is already the one of the editor.
        if (!Engine.IsViewOverridden())
        {
            Camera.Visit(Engine);
        }
    }
    Engine.SetPlayPaused(bPaused);
}

void PEditorPlay::EndFrame()
{
    bPopupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
}
