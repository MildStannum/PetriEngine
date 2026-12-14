#include "Editor/EditorApplication.h"

#include "ContentBrowserPanel.h"
#include "Core/Misc/CpuTimes.h"
#include "DetailsPanel.h"
#include "EditMenu.h"
#include "EditorActions.h"
#include "EditorCamera.h"
#include "EditorPlay.h"
#include "EditorSelection.h"
#include "Gui/Gui.h"
#include "Launch/Engine.h"
#include "Launch/EngineWidget.h"
#include "OutlinerPanel.h"
#include "OutputLogPanel.h"
#include "RenderPassesPanel.h"
#include "SceneFileMenu.h"
#include "TimelinePanel.h"
#include "ViewportPanel.h"

#include <imgui.h>

// For ImHashStr(), BeginViewportSideBar(), the window settings and DockBuilder only.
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
    POutputLogPanel OutputLog;
    PTimelinePanel Timeline;
    bool bShowOutliner = true;
    bool bShowDetails = true;
    bool bShowContentBrowser = true;
    bool bShowRenderPasses = true;
    bool bShowOutputLog = true;
    bool bShowTimeline = true;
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
    ImGui::DockBuilderDockWindow(PRenderPassesPanel::Title, Left);
    ImGui::DockBuilderDockWindow(POutputLogPanel::Title, Bottom);
    ImGui::DockBuilderDockWindow(PTimelinePanel::Title, Bottom);
    ImGui::DockBuilderFinish(DockSpace);
}

// If the next window is not in the layout file, which may be older than the window, it becomes a tab next to the other.
void DockNextWindowWith(const char* Title)
{
    const ImGuiWindowSettings* Settings = ImGui::FindWindowSettingsByID(ImHashStr(Title));
    if (Settings && Settings->DockId != 0)
    {
        ImGui::SetNextWindowDockID(Settings->DockId, ImGuiCond_FirstUseEver);
    }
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
        State->ContentBrowser.GetRenderedThumbnails().Initialize(Engine);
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
    UpdateFrame(Engine, DeltaSeconds);
    Project.Update(Engine, DeltaSeconds);
    DrawPanels(Engine);

    // After everything that can change or unload assets.
    PE_CPU_SCOPE("Editor");
    State->ContentBrowser.GetRenderedThumbnails().Extract(Engine);
}

void PEditorApplication::Upload(PEngine& Engine, PCommandList& List)
{
    Project.Upload(Engine, List);
    State->ContentBrowser.GetRenderedThumbnails().Upload(List);
}

void PEditorApplication::BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph)
{
    Project.BuildRenderGraph(Engine, Graph);
    State->ContentBrowser.GetRenderedThumbnails().AddPasses(Graph);
}

void PEditorApplication::UpdateFrame(PEngine& Engine, float DeltaSeconds)
{
    PE_CPU_SCOPE("Editor");
    HandlePlayRequest(Engine);
    if (!State->Viewport.IsDraggingGizmo())
    {
        State->Play.HandleShortcuts(Engine);
    }

    // The dock space has to come before the windows in it.
    State->OutputLog.Update();
    DrawMenuBar(Engine);
    DrawToolbar(Engine);
    DrawDockSpace();
    State->SceneFileMenu.Update(Engine);
    State->ContentBrowser.Update(Engine, State->bShowContentBrowser);
    if (State->EditMenu.Update(Engine, State->Actions.GetHistory(), State->Selection))
    {
        Project.OnSceneChanged(Engine, PSceneChange::Restored);
    }
    State->Camera.Update(Engine, DeltaSeconds);
}

void PEditorApplication::DrawPanels(PEngine& Engine)
{
    PE_CPU_SCOPE("Editor");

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
    State->Viewport.Draw(Engine, State->Selection, State->Actions);
    if (State->bShowContentBrowser)
    {
        State->ContentBrowser.Draw(
            Engine, State->Selection, State->Actions, State->SceneFileMenu, State->bShowContentBrowser);
    }
    if (State->bShowRenderPasses)
    {
        DockNextWindowWith("Engine");
        PRenderPassesPanel::Draw(Engine, State->bShowRenderPasses);
    }
    if (State->bShowOutputLog)
    {
        DockNextWindowWith(PContentBrowserPanel::Title);
        State->OutputLog.Draw(State->bShowOutputLog);
    }
    State->Timeline.Update(Engine, State->Selection);
    if (State->bShowTimeline)
    {
        DockNextWindowWith(PContentBrowserPanel::Title);
        State->Timeline.Draw(Engine, State->Play, State->bShowTimeline);
    }

    // One drag or one input is one edit. The widgets do not always tell when it ends, such as one that went away.
    if (!ImGui::IsAnyItemActive() && !State->Viewport.IsDraggingGizmo())
    {
        State->Actions.GetHistory().CloseEdit(Engine);
    }
    State->Play.EndFrame();
}

void PEditorApplication::HandlePlayRequest(PEngine& Engine)
{
    const PPlayRequest Request = State->Play.ConsumeRequest();
    if (Request == PPlayRequest::None)
    {
        return;
    }
    if (!Engine.IsPlaying())
    {
        State->Play.Start(Engine, State->Actions.GetHistory());
        Engine.SetPlayPaused(Request == PPlayRequest::Preview);
    }
    else if (Request == PPlayRequest::TogglePause)
    {
        PEditorPlay::SetPaused(Engine, State->Camera, !Engine.IsPlayPaused());
    }
    else
    {
        StopPlay(Engine);
    }
}

void PEditorApplication::StopPlay(PEngine& Engine)
{
    State->Viewport.CancelDrag();
    State->Play.Stop(Engine, State->Selection, State->Camera);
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
        ImGui::MenuItem(PRenderPassesPanel::Title, nullptr, &State->bShowRenderPasses);
        ImGui::MenuItem(POutputLogPanel::Title, nullptr, &State->bShowOutputLog);
        ImGui::MenuItem(PTimelinePanel::Title, nullptr, &State->bShowTimeline);
        ImGui::Separator();
        bResetLayout = ImGui::MenuItem("Reset Layout");
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void PEditorApplication::DrawToolbar(const PEngine& Engine)
{
    const ImVec2 Padding(ImGui::GetStyle().WindowPadding.x, ImGui::GetStyle().FramePadding.y);
    const float Height = ImGui::GetFrameHeight() + Padding.y * 2.0f;
    constexpr ImGuiWindowFlags Flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                       ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Padding);
    const bool bVisible = ImGui::BeginViewportSideBar(
        "##Toolbar", ImGui::GetMainViewport(), ImGuiDir_Up, Height, Flags);
    ImGui::PopStyleVar();
    if (bVisible)
    {
        State->Play.DrawButtons(Engine);
        ImGui::SameLine();
        PEngineWidget::DrawCaptureButton();
        DrawErrorButton();
    }
    ImGui::End();
}

void PEditorApplication::DrawErrorButton()
{
    const int32 Count = State->OutputLog.GetNewErrorCount();
    if (Count == 0)
    {
        return;
    }
    const PString Text = PString::Format("{} {}", Count, Count == 1 ? "error" : "errors");
    const float Width = ImGui::CalcTextSize(Text.CStr()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - Width);
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(190, 45, 45, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(215, 65, 65, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(160, 35, 35, 255));
    if (ImGui::Button((Text + "###Errors").CStr()))
    {
        State->bShowOutputLog = true;
        State->OutputLog.Focus();
    }
    ImGui::PopStyleColor(3);
    ImGui::SetItemTooltip("New in the output log");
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
        State->bShowRenderPasses = true;
        State->bShowOutputLog = true;
        State->bShowTimeline = true;
        bResetLayout = false;
    }
    ImGui::DockSpaceOverViewport(DockSpace);
}
