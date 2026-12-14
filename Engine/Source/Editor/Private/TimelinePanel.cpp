#include "TimelinePanel.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "EditorPlay.h"
#include "EditorSelection.h"
#include "Launch/Engine.h"
#include "Scene/AnimationComponent.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <algorithm>

void PTimelinePanel::Update(PEngine& Engine, const PEditorSelection& Selection)
{
    PScene& Scene = Engine.GetScene();
    PEntityHandle Entity = Selection.Get(Scene);
    while (Entity.IsValid() && !Scene.FindComponent<PAnimationComponent>(Entity))
    {
        Entity = Scene.GetParent(Entity);
    }
    if (Entity.IsValid())
    {
        Target = Entity;
    }
    else if (!Scene.IsAlive(Target) || !Scene.FindComponent<PAnimationComponent>(Target))
    {
        Target = PEntityHandle();
    }
}

void PTimelinePanel::Draw(PEngine& Engine, PEditorPlay& Play, bool& bOpen)
{
    const ImVec2 WorkSize = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(WorkSize.x * 0.5f, WorkSize.y * 0.2f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(Title, &bOpen))
    {
        DrawContents(Engine, Play);
    }
    ImGui::End();
}

void PTimelinePanel::DrawContents(PEngine& Engine, PEditorPlay& Play)
{
    if (!Target.IsValid())
    {
        ImGui::TextDisabled("Select an entity with an Animation component, or one below it.");
        return;
    }
    PScene& Scene = Engine.GetScene();
    PAnimationComponent& Component = *Scene.FindComponent<PAnimationComponent>(Target);
    PAssetManager& Assets = Engine.GetAssetManager();
    const PAnimationAssetHandle Handle = Component.Clip.IsValid() ? Assets.LoadAnimation(Component.Clip)
                                                                  : PAnimationAssetHandle();
    ImGui::TextUnformatted(Scene.GetName(Target).CStr());
    ImGui::SameLine();
    if (!Handle.IsValid())
    {
        ImGui::TextDisabled("No clip.");
        return;
    }
    const PAnimationAsset& Clip = Assets.GetAnimation(Handle);
    UpdateKeys(Clip);
    const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Component.Clip);
    ImGui::TextDisabled("%s", Info ? Info->Name.CStr() : "(missing)");

    // Before the widgets, so that it stays in its place while they change the time.
    const float Duration = Clip.Data.Duration;
    const float* const NextKey = std::upper_bound(KeyTimes.Begin(), KeyTimes.End(), Component.Time);
    const float* const ThisKey = std::lower_bound(KeyTimes.Begin(), KeyTimes.End(), Component.Time);
    ImGui::SameLine(0.0f, ImGui::GetFontSize() * 2.0f);
    ImGui::Text("%.3f / %.3f s", Component.Time, Duration);
    ImGui::SameLine(0.0f, ImGui::GetFontSize() * 2.0f);
    ImGui::Text("Key %d / %d", static_cast<int32>(NextKey - KeyTimes.Begin()), KeyTimes.Num());

    const bool bPlaying = Engine.IsPlaying();
    const char* Label = bPlaying ? (Engine.IsPlayPaused() ? "Resume###Play" : "Pause###Play") : "Preview###Play";
    if (ImGui::Button(Label))
    {
        Play.SetRequest(bPlaying ? PPlayRequest::TogglePause : PPlayRequest::Preview);
    }
    if (!bPlaying)
    {
        ImGui::SetItemTooltip("Starts Play paused");
    }
    ImGui::BeginDisabled(!bPlaying);
    ImGui::SameLine();
    if (ImGui::Button("<") && ThisKey != KeyTimes.Begin())
    {
        Component.Time = *(ThisKey - 1);
    }
    ImGui::SetItemTooltip("Previous key");
    ImGui::SameLine();
    if (ImGui::Button(">") && NextKey != KeyTimes.End())
    {
        Component.Time = *NextKey;
    }
    ImGui::SetItemTooltip("Next key");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);

    // Rounding would keep the slider from reaching the last key.
    constexpr ImGuiSliderFlags Flags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat;
    ImGui::SliderFloat("##Time", &Component.Time, 0.0f, Duration, "%.3f s", Flags);
    ImGui::EndDisabled();
}

void PTimelinePanel::UpdateKeys(const PAnimationAsset& Clip)
{
    if (KeyClip == Clip.Guid && KeyRevision == Clip.Revision)
    {
        return;
    }
    KeyClip = Clip.Guid;
    KeyRevision = Clip.Revision;
    KeyTimes.Clear();
    for (const PAnimationTrack& Track : Clip.Data.Tracks)
    {
        if (Track.Times.Num() > KeyTimes.Num())
        {
            KeyTimes = Track.Times;
        }
    }
}
