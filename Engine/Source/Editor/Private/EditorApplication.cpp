#include "Editor/EditorApplication.h"

#include "ContentBrowserPanel.h"
#include "DetailsPanel.h"
#include "EditMenu.h"
#include "EditorActions.h"
#include "EditorCamera.h"
#include "EditorPlay.h"
#include "EditorSelection.h"
#include "Gui/Gui.h"
#include "Launch/Engine.h"
#include "OutlinerPanel.h"
#include "SceneFileMenu.h"
#include "ViewportPanel.h"

#include <imgui.h>

// For ImHashStr() and DockBuilder only.
#include <imgui_internal.h>

// What the panels share, and the panels.
struct PEditorState
{
    PEditorSelection Selection;
    PEditorActions Actions;
    PEditorCamera Camera;
    PEditorPlay Play;
    PSceneFileMenu SceneFileMenu;
    PEditMenu EditMenu;
    POutlinerPanel Outliner;
    PDetailsPanel Details;
    PViewportPanel Viewport;
    PContentBrowserPanel ContentBrowser;
    bool bShowOutliner = true;
    bool bShowDetails = true;
    bool bShowContentBrowser = true;
};

namespace
{
void BuildDefaultLayout(ImGuiID DockSpace)
{
    constexpr float BottomRatio = 0.3f;
    constexpr float LeftRatio = 0.28f;
    constexpr float RightRatio = 0.38f;
    constexpr float OutlinerRatio = 0.4f;
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(DockSpace);
    ImGui::DockBuilderAddNode(DockSpace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodePos(DockSpace, Viewport->WorkPos);
    ImGui::DockBuilderSetNodeSize(DockSpace, Viewport->WorkSize);

    ImGuiID Top = 0;
    const ImGuiID Bottom = ImGui::DockBuilderSplitNode(DockSpace, ImGuiDir_Down, BottomRatio, nullptr, &Top);
    ImGuiID Center = 0;
    const ImGuiID Left = ImGui::DockBuilderSplitNode(Top, ImGuiDir_Left, LeftRatio, nullptr, &Center);
    ImGuiID Details = 0;
    const ImGuiID Right = ImGui::DockBuilderSplitNode(Center, ImGuiDir_Right, RightRatio, nullptr, &Center);
    const ImGuiID Outliner = ImGui::DockBuilderSplitNode(Right, ImGuiDir_Up, OutlinerRatio, nullptr, &Details);
    ImGui::DockBuilderDockWindow("Engine", Left);
    ImGui::DockBuilderDockWindow(POutlinerPanel::Title, Outliner);
    ImGui::DockBuilderDockWindow(PDetailsPanel::Title, Details);
    ImGui::DockBuilderDockWindow(PViewportPanel::Title, Center);
    ImGui::DockBuilderDockWindow(PContentBrowserPanel::Title, Bottom);
    ImGui::DockBuilderFinish(DockSpace);
}
}

PEditorApplication::PEditorApplication(PApplication& InProject)
    : Project(InProject),
      State(PUniquePtr<PEditorState>::Make())
{
}

PEditorApplication::~PEditorApplication() = default;

PResult<void> PEditorApplication::Initialize(PEngine& Engine)
{
    // Not the file of a run without the editor, which would undock the windows.
    Engine.GetGui().SetLayoutFile("Editor.ini");
    Engine.SetPlaying(false);
    State->SceneFileMenu.Initialize(Engine);
    State->ContentBrowser.Initialize(Engine);

    // After the project, so that the passes of the editor come last.
    const PResult<void> Initialized = Project.Initialize(Engine);
    if (Initialized.IsOk())
    {
        State->Viewport.Initialize(Engine, State->Selection);
        State->Camera.Reset(Engine);
    }
    return Initialized;
}

void PEditorApplication::Shutdown(PEngine& Engine)
{
    State->ContentBrowser.Shutdown(Engine);
    State->Viewport.Shutdown(Engine);
    Engine.SetViewportSize(0, 0);
    Project.Shutdown(Engine);
}

void PEditorApplication::OnResize(PEngine& Engine, int32 Width, int32 Height)
{
    Project.OnResize(Engine, Width, Height);
}

void PEditorApplication::OnSceneChanged(PEngine& Engine, PSceneChange Change)
{
    // A scene that the project loads during play goes away when the play stops.
    const bool bNewScene = Change == PSceneChange::Replaced && !Engine.IsPlaying();
    if (bNewScene)
    {
        State->Actions.GetHistory().Clear();
    }
    Project.OnSceneChanged(Engine, Change);
    if (bNewScene)
    {
        State->Camera.Reset(Engine);
    }
}

bool PEditorApplication::CanClose(PEngine& Engine)
{
    if (Engine.IsPlaying())
    {
        // What is typed belongs to the scene that goes away.
        if (State->SceneFileMenu.FinishTyping(Engine))
        {
            return false;
        }
        StopPlay(Engine);
    }
    return State->SceneFileMenu.CanClose(Engine) && Project.CanClose(Engine);
}

void PEditorApplication::UpdatePlay(PEngine& Engine, float DeltaSeconds)
{
    Project.UpdatePlay(Engine, DeltaSeconds);
}

void PEditorApplication::Update(PEngine& Engine, float DeltaSeconds)
{
    if (State->Play.ConsumeRequest())
    {
        if (Engine.IsPlaying())
        {
            StopPlay(Engine);
        }
        else
        {
            State->Play.Start(Engine, State->Actions.GetHistory());
        }
    }
    if (!State->Viewport.IsDraggingGizmo())
    {
        State->Play.HandleShortcuts(Engine);
    }

    // The dock space has to come before the windows in it.
    DrawMenuBar(Engine);
    DrawDockSpace();
    State->SceneFileMenu.Update(Engine);
    State->ContentBrowser.Update(Engine, State->bShowContentBrowser);
    PEditorHistory& History = State->Actions.GetHistory();
    if (State->EditMenu.Update(Engine, History, State->Selection))
    {
        Project.OnSceneChanged(Engine, PSceneChange::Restored);
    }
    State->Camera.Update(Engine, DeltaSeconds);
    Project.Update(Engine, DeltaSeconds);

    // The details follow a frame later, so that a value that is being typed goes to its entity first.
    const PEditorSelection ShownSelection = State->Selection;
    if (State->bShowOutliner)
    {
        State->Outliner.Draw(Engine, State->Selection, State->Actions, State->bShowOutliner);
    }
    if (State->bShowDetails)
    {
        State->Details.Draw(Engine, ShownSelection, State->Actions, State->bShowDetails);
    }
    State->Viewport.Draw(Engine, State->Selection, State->Actions, State->Play);
    if (State->bShowContentBrowser)
    {
        State->ContentBrowser.Draw(
            Engine, State->Selection, State->Actions, State->SceneFileMenu, State->bShowContentBrowser);
    }

    // One drag or one input is one edit. The widgets do not always tell when it ends, such as one that went away.
    if (!ImGui::IsAnyItemActive() && !State->Viewport.IsDraggingGizmo())
    {
        History.CloseEdit(Engine);
    }
    State->Play.EndFrame();
}

void PEditorApplication::BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph)
{
    Project.BuildRenderGraph(Engine, Graph);
}

void PEditorApplication::StopPlay(PEngine& Engine)
{
    State->Viewport.CancelDrag();
    State->Play.Stop(Engine, State->Selection);
}

void PEditorApplication::DrawMenuBar(const PEngine& Engine)
{
    if (!ImGui::BeginMainMenuBar())
    {
        return;
    }
    State->SceneFileMenu.DrawMenu(Engine);
    State->EditMenu.DrawMenu(Engine, State->Actions.GetHistory());
    if (ImGui::BeginMenu("Window"))
    {
        ImGui::MenuItem(POutlinerPanel::Title, nullptr, &State->bShowOutliner);
        ImGui::MenuItem(PDetailsPanel::Title, nullptr, &State->bShowDetails);
        ImGui::MenuItem(PContentBrowserPanel::Title, nullptr, &State->bShowContentBrowser);
        ImGui::Separator();
        bResetLayout = ImGui::MenuItem("Reset Layout");
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void PEditorApplication::DrawDockSpace()
{
    const ImGuiID DockSpace = ImHashStr("EditorDockSpace");
    if (bResetLayout || !ImGui::DockBuilderGetNode(DockSpace))
    {
        BuildDefaultLayout(DockSpace);
        State->bShowOutliner = true;
        State->bShowDetails = true;
        State->bShowContentBrowser = true;
        bResetLayout = false;
    }
    ImGui::DockSpaceOverViewport(DockSpace);
}
