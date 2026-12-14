#include "Launch/EngineWidget.h"

#include "Core/Misc/CpuTimes.h"
#include "Launch/Engine.h"
#include "RenderCore/RenderGraph.h"
#include "RHI/RenderDoc.h"

#include <imgui.h>

namespace
{
float GetTotalGpuMilliseconds(const PArray<PRenderGraphPassInfo>& Passes)
{
    float Total = 0.0f;
    PArray<PName> Names;
    for (const PRenderGraphPassInfo& Pass : Passes)
    {
        // Passes with the same name share one time.
        if (Pass.GpuMilliseconds >= 0.0f && !Names.Contains(Pass.Name))
        {
            Total += Pass.GpuMilliseconds;
            Names.Add(Pass.Name);
        }
    }
    return Total;
}

// Passes can have the same name.
int32 CountEarlier(const PArray<PRenderGraphPassInfo>& Passes, int32 Index)
{
    int32 Count = 0;
    for (int32 Earlier = 0; Earlier < Index; ++Earlier)
    {
        Count += Passes[Earlier].Name == Passes[Index].Name ? 1 : 0;
    }
    return Count;
}

// A row below the pass.
void BeginDetailRow()
{
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(1);
    ImGui::AlignTextToFramePadding();
}

void EndDetailRow(const char* Use)
{
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(Use);
}

void DrawPassDetails(PRenderGraphPool& Pool, const PRenderGraphPassInfo& Pass)
{
    for (const PName Name : Pass.Reads)
    {
        BeginDetailRow();
        ImGui::TextUnformatted(Name.ToString().CStr());
        EndDetailRow("read");
    }
    for (const PName Name : Pass.Writes)
    {
        BeginDetailRow();
        if (Name == PFrameResource::BackBuffer || Name == PRenderGraphPool::DebugViewName)
        {
            ImGui::TextUnformatted(Name.ToString().CStr());
        }
        else
        {
            if (ImGui::SmallButton(Name.ToString().CStr()))
            {
                Pool.SetDebugView({Pass.Name, Name});
            }
            ImGui::SetItemTooltip("Open the debug view");
        }
        EndDetailRow("write");
    }
    if (!Pass.Origin.IsEmpty())
    {
        BeginDetailRow();
        ImGui::TextUnformatted(Pass.Origin.CStr());
        EndDetailRow("origin");
    }
}
}

void PEngineWidget::DrawCaptureButton()
{
    const bool bAvailable = PRenderDoc::IsAvailable();
    ImGui::BeginDisabled(!bAvailable);
    if (ImGui::Button("Capture Frame"))
    {
        PRenderDoc::CaptureFrame();
    }
    ImGui::EndDisabled();
    const char* Problem = PRenderDoc::IsInstalled() ? "Enable \"Load RenderDoc\" in the \"Engine\" window and restart"
                                                    : "RenderDoc is not installed";
    ImGui::SetItemTooltip("%s", bAvailable ? "Alt+F12" : Problem);
}

void PEngineWidget::DrawRenderPasses(PEngine& Engine)
{
    PRenderGraphPool& Pool = Engine.GetRenderGraphPool();
    const PArray<PRenderGraphPassInfo>& Passes = Pool.GetPasses();
    ImGui::Text("Passes: %d, Pooled textures: %d", Passes.Num(), Pool.GetTextureCount());
    constexpr float MiB = 1048576.0f;
    ImGui::Text(
        "Memory: %.1f / %.1f MiB in %d %s",
        static_cast<float>(Pool.GetPeakBytes()) / MiB,
        static_cast<float>(Pool.GetHeapBytes()) / MiB,
        Pool.GetHeapCount(),
        Pool.GetHeapCount() == 1 ? "heap" : "heaps");
    constexpr ImGuiTableFlags Flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                      ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_NoKeepColumnsVisible;
    if (ImGui::BeginTable("Passes", 4, Flags))
    {
        ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_IndentDisable);
        ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_IndentEnable);
        ImGui::TableSetupColumn("GPU ms");
        ImGui::TableSetupColumn("Type");
        ImGui::TableHeadersRow();
        for (int32 Index = 0; Index < Passes.Num(); ++Index)
        {
            const PRenderGraphPassInfo& Pass = Passes[Index];

            // Not the index, which changes when a pass comes or goes.
            ImGui::PushID(Pass.Name.ToString().CStr());
            ImGui::PushID(CountEarlier(Passes, Index));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool bEnabled = Pool.IsPassEnabled(Pass.Name);
            if (Pass.Name != PRenderGraphPool::DebugViewName && ImGui::Checkbox("##Enabled", &bEnabled))
            {
                Pool.SetPassEnabled(Pass.Name, bEnabled);
            }
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            const bool bOpen = ImGui::TreeNode("Pass", "%s", Pass.Name.ToString().CStr());
            ImGui::TableNextColumn();
            if (Pass.GpuMilliseconds >= 0.0f)
            {
                ImGui::Text("%.3f", Pass.GpuMilliseconds);
            }
            else
            {
                const char* State = GetPassStateName(Pass);
                ImGui::TextUnformatted(PStringView(State).IsEmpty() ? "-" : State);
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(GetPassTypeName(Pass.Type));
            if (bOpen)
            {
                DrawPassDetails(Pool, Pass);
                ImGui::TreePop();
            }
            ImGui::PopID();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Text("Total: %.3f ms", GetTotalGpuMilliseconds(Passes));
}

void PEngineWidget::DrawCpuTimes()
{
    constexpr ImGuiTableFlags Flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                      ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_NoKeepColumnsVisible;
    if (!ImGui::BeginTable("CpuTimes", 3, Flags))
    {
        return;
    }
    ImGui::TableSetupColumn("Scope");
    ImGui::TableSetupColumn("CPU ms");
    ImGui::TableSetupColumn("Count");
    ImGui::TableHeadersRow();
    for (const PCpuTime& Time : PCpuTimes::GetAverages())
    {
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(Time.Name.ToString().CStr());
        ImGui::TableNextColumn();
        if (Time.Milliseconds >= 0.0f)
        {
            ImGui::Text("%.3f", Time.Milliseconds);
        }
        ImGui::TableNextColumn();
        ImGui::Text("%.4g", Time.Count);
    }
    ImGui::EndTable();
}

const char* PEngineWidget::GetPassTypeName(PRenderGraphPassType Type)
{
    switch (Type)
    {
        case PRenderGraphPassType::Raster:
            return "raster";
        case PRenderGraphPassType::Fullscreen:
            return "fullscreen";
        case PRenderGraphPassType::Compute:
            return "compute";
    }
    return "";
}

const char* PEngineWidget::GetPassStateName(const PRenderGraphPassInfo& Pass)
{
    if (Pass.bReplaced)
    {
        return "replaced";
    }
    if (Pass.bDisabled)
    {
        return "disabled";
    }
    if (Pass.bSkipped)
    {
        return "skipped";
    }
    return Pass.bCulled ? "culled" : "";
}
