#include "DebugUi.h"

#include "Core/Misc/Settings.h"
#include "Launch/Engine.h"
#include "RHI/Device.h"
#include "RHI/RenderDoc.h"
#include "RHI/SwapChain.h"
#include "SettingKeys.h"

#include <imgui.h>

PDebugUi::PDebugUi(bool bInVSync, bool bInGpuBasedValidation, bool bInLoadRenderDoc)
    : bVSync(bInVSync),
      bGpuBasedValidation(bInGpuBasedValidation),
      bLoadRenderDoc(bInLoadRenderDoc)
{
}

void PDebugUi::Draw(PEngine& Engine, double DeltaSeconds)
{
    UpdateFrameTime(DeltaSeconds);

    const PDevice& Device = Engine.GetDevice();
    PSwapChain& SwapChain = Engine.GetSwapChain();

    // The bottom left corner, away from the default position of other windows.
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const float Margin = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(
        ImVec2(Viewport->WorkPos.x + Margin, Viewport->WorkPos.y + Viewport->WorkSize.y - Margin),
        ImGuiCond_FirstUseEver,
        ImVec2(0.0f, 1.0f));

    if (ImGui::Begin("Engine"))
    {
        ImGui::Text("%.2f ms (%.0f FPS)", FrameSeconds * 1000.0, FrameSeconds > 0.0 ? 1.0 / FrameSeconds : 0.0);
        ImGui::Text("%s, %dx%d", Device.GetAdapterName().CStr(), SwapChain.GetWidth(), SwapChain.GetHeight());
        if (Device.IsDebugLayerEnabled())
        {
            ImGui::Text("Debug layer messages: %d", Device.GetDebugMessageCount());
        }
        else
        {
            ImGui::TextUnformatted("Debug layer: off");
        }

        if (ImGui::Checkbox("VSync", &bVSync))
        {
            SwapChain.SetVSync(bVSync);
            PSettings::SetBool(PSettingKeys::VSync, bVSync);
        }

        ImGui::BeginDisabled(!Device.IsDebugLayerEnabled());
        if (ImGui::Checkbox("GPU-Based Validation (next launch)", &bGpuBasedValidation))
        {
            PSettings::SetBool(PSettingKeys::GpuBasedValidation, bGpuBasedValidation);
        }
        ImGui::EndDisabled();
        if (Device.IsGpuBasedValidationEnabled())
        {
            ImGui::SameLine();
            ImGui::TextUnformatted("active");
        }

        ImGui::BeginDisabled(!PRenderDoc::IsInstalled());
        if (ImGui::Checkbox("Load RenderDoc (next launch)", &bLoadRenderDoc))
        {
            PSettings::SetBool(PSettingKeys::LoadRenderDoc, bLoadRenderDoc);
        }
        ImGui::EndDisabled();

        DrawCaptureButton();
    }
    ImGui::End();
}

void PDebugUi::UpdateFrameTime(double DeltaSeconds)
{
    PeriodSeconds += DeltaSeconds;
    ++PeriodFrameCount;
    if (PeriodSeconds >= AveragePeriod)
    {
        FrameSeconds = PeriodSeconds / PeriodFrameCount;
        PeriodSeconds = 0.0;
        PeriodFrameCount = 0;
    }
}

void PDebugUi::DrawCaptureButton()
{
    const bool bAvailable = PRenderDoc::IsAvailable();
    ImGui::BeginDisabled(!bAvailable);
    if (ImGui::Button("Capture Frame"))
    {
        PRenderDoc::CaptureFrame();
    }
    ImGui::EndDisabled();
    if (!bAvailable)
    {
        ImGui::SetItemTooltip(
            "%s", PRenderDoc::IsInstalled() ? "Enable \"Load RenderDoc\" and restart" : "RenderDoc is not installed");
    }
}
