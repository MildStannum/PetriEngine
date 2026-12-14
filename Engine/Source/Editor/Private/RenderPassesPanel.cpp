#include "RenderPassesPanel.h"

#include "Launch/EngineWidget.h"

#include <imgui.h>

void PRenderPassesPanel::Draw(PEngine& Engine, bool& bOpen)
{
    const ImVec2 WorkSize = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(WorkSize.x * 0.3f, WorkSize.y * 0.5f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(Title, &bOpen))
    {
        PEngineWidget::DrawRenderPasses(Engine);
    }
    ImGui::End();
}
