#include "Editor/EditorApplication.h"

#include "DetailsPanel.h"
#include "EditorActions.h"
#include "EditorSelection.h"
#include "Gui/Gui.h"
#include "Launch/Engine.h"
#include "OutlinerPanel.h"
#include "SceneFileMenu.h"

#include <imgui.h>

// For ImHashStr() and DockBuilder only.
#include <imgui_internal.h>

#include <algorithm>

// What the panels share, and the panels.
struct PEditorState
{
    PEditorSelection Selection;
    PEditorActions Actions;
    PSceneFileMenu SceneFileMenu;
    POutlinerPanel Outliner;
    PDetailsPanel Details;
    bool bShowOutliner = true;
    bool bShowDetails = true;
};

namespace
{
constexpr const char* ViewportTitle = "Viewport";

void BuildDefaultLayout(ImGuiID DockSpace)
{
    constexpr float LeftRatio = 0.28f;
    constexpr float RightRatio = 0.38f;
    constexpr float OutlinerRatio = 0.4f;
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(DockSpace);
    ImGui::DockBuilderAddNode(DockSpace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodePos(DockSpace, Viewport->WorkPos);
    ImGui::DockBuilderSetNodeSize(DockSpace, Viewport->WorkSize);

    ImGuiID Center = 0;
    const ImGuiID Left = ImGui::DockBuilderSplitNode(DockSpace, ImGuiDir_Left, LeftRatio, nullptr, &Center);
    ImGuiID Details = 0;
    const ImGuiID Right = ImGui::DockBuilderSplitNode(Center, ImGuiDir_Right, RightRatio, nullptr, &Center);
    const ImGuiID Outliner = ImGui::DockBuilderSplitNode(Right, ImGuiDir_Up, OutlinerRatio, nullptr, &Details);
    ImGui::DockBuilderDockWindow("Engine", Left);
    ImGui::DockBuilderDockWindow(POutlinerPanel::Title, Outliner);
    ImGui::DockBuilderDockWindow(PDetailsPanel::Title, Details);
    ImGui::DockBuilderDockWindow(ViewportTitle, Center);
    ImGui::DockBuilderFinish(DockSpace);
}

void DrawViewport(PEngine& Engine)
{
    const ImVec2 WorkSize = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(WorkSize.x * 0.5f, WorkSize.y * 0.5f), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool bVisible = ImGui::Begin(
        ViewportTitle, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    bool bHovered = false;
    if (bVisible)
    {
        // One texel for each pixel.
        const ImVec2 Available = ImGui::GetContentRegionAvail();
        const int32 Width = std::max(static_cast<int32>(Available.x), 1);
        const int32 Height = std::max(static_cast<int32>(Available.y), 1);
        Engine.SetViewportSize(Width, Height);
        ImGui::Image(
            Engine.GetGui().GetTextureId(Engine.GetViewportTexture()),
            ImVec2(static_cast<float>(Width), static_cast<float>(Height)));
        bHovered = ImGui::IsItemHovered();
    }
    Engine.SetViewportHovered(bHovered);
    ImGui::End();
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
    State->SceneFileMenu.Initialize(Engine);
    return Project.Initialize(Engine);
}

void PEditorApplication::Shutdown(PEngine& Engine)
{
    Engine.SetViewportSize(0, 0);
    Project.Shutdown(Engine);
}

void PEditorApplication::OnResize(PEngine& Engine, int32 Width, int32 Height)
{
    Project.OnResize(Engine, Width, Height);
}

void PEditorApplication::OnSceneChanged(PEngine& Engine)
{
    Project.OnSceneChanged(Engine);
}

bool PEditorApplication::CanClose(PEngine& Engine)
{
    return State->SceneFileMenu.CanClose(Engine) && Project.CanClose(Engine);
}

void PEditorApplication::Update(PEngine& Engine, float DeltaSeconds)
{
    // The dock space has to come before the windows in it.
    DrawMenuBar();
    DrawDockSpace();
    State->SceneFileMenu.Update(Engine);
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
    DrawViewport(Engine);
}

void PEditorApplication::BuildRenderGraph(PEngine& Engine, PRenderGraph& Graph)
{
    Project.BuildRenderGraph(Engine, Graph);
}

void PEditorApplication::DrawMenuBar()
{
    if (!ImGui::BeginMainMenuBar())
    {
        return;
    }
    State->SceneFileMenu.DrawMenu();
    if (ImGui::BeginMenu("Window"))
    {
        ImGui::MenuItem(POutlinerPanel::Title, nullptr, &State->bShowOutliner);
        ImGui::MenuItem(PDetailsPanel::Title, nullptr, &State->bShowDetails);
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
        bResetLayout = false;
    }
    ImGui::DockSpaceOverViewport(DockSpace);
}
