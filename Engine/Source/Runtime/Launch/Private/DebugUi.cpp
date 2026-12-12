#include "DebugUi.h"

#include "Core/Misc/Json.h"
#include "Core/Misc/Path.h"
#include "Core/Misc/Settings.h"
#include "Launch/Engine.h"
#include "RenderCore/PassFiles.h"
#include "RenderCore/PipelineCache.h"
#include "RenderCore/RenderGraphPool.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderParameters.h"
#include "RHI/Device.h"
#include "RHI/RenderDoc.h"
#include "RHI/SwapChain.h"
#include "SettingKeys.h"

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <type_traits>
#include <utility>

namespace
{
// " (2 compiling, 1 error)" without the zeros. Empty if both are zero.
PString FormatCounts(int32 CompilingCount, int32 ErrorCount)
{
    PString Text;
    if (CompilingCount > 0)
    {
        Text = PString::Format("{} compiling", CompilingCount);
    }
    if (ErrorCount > 0)
    {
        Text += PString::Format(
            "{}{} {}", Text.IsEmpty() ? "" : ", ", ErrorCount, ErrorCount == 1 ? "error" : "errors");
    }
    return Text.IsEmpty() ? Text : " (" + Text + ")";
}

// Such as "Triangle.hlsl VertexMain (v3), compiling".
PString GetShaderLabel(const PShader& Shader)
{
    const PShaderDesc& Desc = Shader.GetDesc();
    PString Label = PString::Format(
        "{} {} (v{})", PPath(Desc.VirtualPath).GetFileName(), Desc.EntryPoint, Shader.GetVersion());
    if (Shader.IsCompiling())
    {
        Label += ", compiling";
    }
    if (Shader.HasPendingBytecode())
    {
        Label += ", waiting to apply";
    }
    if (!Shader.GetError().IsEmpty())
    {
        Label += ", error";
    }
    return Label;
}

void DrawConstantBuffer(const PShaderConstantBuffer& Buffer)
{
    // The part after ### keeps the node open while the rest changes.
    const PString Label = PString::Format("{0} (b{1}, {2} bytes)###{0}", Buffer.Name, Buffer.Register, Buffer.Size);
    if (!ImGui::TreeNode(Label.CStr()))
    {
        return;
    }
    if (ImGui::BeginTable("Variables", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg))
    {
        ImGui::TableSetupColumn("Type");
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Offset");
        ImGui::TableSetupColumn("Size");
        ImGui::TableHeadersRow();
        for (const PShaderVariable& Variable : Buffer.Variables)
        {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(Variable.TypeName.CStr());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(Variable.Name.CStr());
            if (Variable.ArrayCount > 0)
            {
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::Text("[%u]", Variable.ArrayCount);
            }
            ImGui::TableNextColumn();
            ImGui::Text("%u", Variable.Offset);
            ImGui::TableNextColumn();
            ImGui::Text("%u", Variable.Size);
        }
        ImGui::EndTable();
    }
    ImGui::TreePop();
}

// A scalar or a vector of up to four numbers.
bool HasNumberWidget(const PShaderVariable& Variable)
{
    const bool bNumber = Variable.BaseType == PShaderBaseType::Float || Variable.BaseType == PShaderBaseType::Int ||
                         Variable.BaseType == PShaderBaseType::Uint;
    return bNumber && Variable.Rows == 1 && Variable.Columns <= 4;
}

bool HasWidget(const PShaderParameter& Parameter)
{
    const PShaderVariable& Variable = Parameter.Variable;
    if (Variable.BaseType == PShaderBaseType::Bool)
    {
        return Variable.Rows == 1 && Variable.Columns == 1;
    }
    if (Parameter.Kind == PShaderParameterKind::Color)
    {
        return Variable.BaseType == PShaderBaseType::Float && Variable.Rows == 1 &&
               (Variable.Columns == 3 || Variable.Columns == 4);
    }
    return HasNumberWidget(Variable);
}

// A slider for Range, and a drag field for the rest. ImGui only supports half of the range of T in sliders.
template <typename T>
bool DrawNumbers(const PShaderParameter& Parameter, ImGuiDataType Type, float Speed, const char* Format, T* Values)
{
    const char* Label = Parameter.Variable.Name.CStr();
    const int Count = Parameter.Variable.Columns;
    const double Largest = static_cast<double>(std::numeric_limits<T>::max() / 2);
    const double Smallest = std::is_unsigned_v<T> ? 0.0 : -Largest;
    if (Parameter.Kind == PShaderParameterKind::Range)
    {
        const T Min = static_cast<T>(std::clamp(Parameter.Min, Smallest, Largest));
        const T Max = static_cast<T>(std::clamp(Parameter.Max, Smallest, Largest));
        return ImGui::SliderScalarN(Label, Type, Values, Count, &Min, &Max, Format);
    }
    const T Min = static_cast<T>(Smallest);
    const T Max = static_cast<T>(Largest);
    const bool bLimited = std::is_unsigned_v<T>;
    return ImGui::DragScalarN(
        Label, Type, Values, Count, Speed, bLimited ? &Min : nullptr, bLimited ? &Max : nullptr, Format);
}

// Returns true if the value changed.
bool DrawParameter(const PShaderParameter& Parameter, uint8* Value)
{
    const PShaderVariable& Variable = Parameter.Variable;
    if (!HasWidget(Parameter))
    {
        ImGui::Text("%s %s", Variable.TypeName.CStr(), Variable.Name.CStr());
        return false;
    }
    if (Variable.BaseType == PShaderBaseType::Bool)
    {
        uint32 Bits = 0;
        std::memcpy(&Bits, Value, sizeof(Bits));
        bool bValue = Bits != 0;
        const bool bChanged = ImGui::Checkbox(Variable.Name.CStr(), &bValue);
        Bits = bValue ? 1 : 0;
        std::memcpy(Value, &Bits, sizeof(Bits));
        return bChanged;
    }
    if (Parameter.Kind == PShaderParameterKind::Color)
    {
        constexpr ImGuiColorEditFlags Flags = ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float;
        float* Color = reinterpret_cast<float*>(Value);
        return Variable.Columns == 3 ? ImGui::ColorEdit3(Variable.Name.CStr(), Color, Flags)
                                     : ImGui::ColorEdit4(Variable.Name.CStr(), Color, Flags);
    }
    switch (Variable.BaseType)
    {
        case PShaderBaseType::Float:
            return DrawNumbers(Parameter, ImGuiDataType_Float, 0.01f, "%.3f", reinterpret_cast<float*>(Value));
        case PShaderBaseType::Int:
            return DrawNumbers(Parameter, ImGuiDataType_S32, 1.0f, "%d", reinterpret_cast<int32*>(Value));
        default:
            return DrawNumbers(Parameter, ImGuiDataType_U32, 1.0f, "%u", reinterpret_cast<uint32*>(Value));
    }
}

PJsonValue ComponentToJson(PShaderBaseType Type, const uint8* Value)
{
    if (Type == PShaderBaseType::Float)
    {
        float Number = 0.0f;
        std::memcpy(&Number, Value, sizeof(Number));
        // Through the shortest text, so that 0.7 does not become 0.699999988.
        const PResult<PJsonValue> Parsed = PJson::Parse(PString::Format("{}", Number));
        return Parsed.IsOk() ? Parsed.GetValue() : PJsonValue(0.0);
    }
    uint32 Bits = 0;
    std::memcpy(&Bits, Value, sizeof(Bits));
    if (Type == PShaderBaseType::Bool)
    {
        return Bits != 0;
    }
    return Type == PShaderBaseType::Int ? PJsonValue(static_cast<int32>(Bits)) : PJsonValue(static_cast<int64>(Bits));
}

// The parameters with a widget, as "Parameters" of a pass file.
PString FormatValues(const PArray<PShaderParameter>& Parameters, const uint8* Values)
{
    PJsonValue Json = PJsonValue::MakeObject();
    for (const PShaderParameter& Parameter : Parameters)
    {
        if (!HasWidget(Parameter))
        {
            continue;
        }
        const PShaderVariable& Variable = Parameter.Variable;
        const uint8* Value = Values + Variable.Offset;
        if (Variable.Columns == 1)
        {
            Json.Set(Variable.Name, ComponentToJson(Variable.BaseType, Value));
            continue;
        }
        PJsonValue Components = PJsonValue::MakeArray();
        for (int32 Index = 0; Index < Variable.Columns; ++Index)
        {
            Components.Add(ComponentToJson(Variable.BaseType, Value + Index * sizeof(uint32)));
        }
        Json.Set(Variable.Name, std::move(Components));
    }
    return PJson::Write(Json);
}

void DrawParameters(PShaderHandle Shader, PShaderParameters& ShaderParameters)
{
    const PArray<PShaderParameter>& Parameters = ShaderParameters.GetParameters(Shader);
    if (Parameters.IsEmpty() || !ImGui::TreeNode("Parameters"))
    {
        return;
    }
    uint8* Values = ShaderParameters.GetValues(Shader);
    for (const PShaderParameter& Parameter : Parameters)
    {
        if (DrawParameter(Parameter, Values + Parameter.Variable.Offset))
        {
            ShaderParameters.MarkChanged(Shader);
        }
    }
    if (ImGui::Button("Reset"))
    {
        ShaderParameters.ResetValues(Shader);
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy Values"))
    {
        ImGui::SetClipboardText(FormatValues(Parameters, Values).CStr());
    }
    ImGui::TreePop();
}

void DrawShader(PShaderHandle Handle, const PShader& Shader, PShaderParameters& ShaderParameters)
{
    const PString Label = GetShaderLabel(Shader) + "###Shader";
    if (!ImGui::TreeNode(Label.CStr()))
    {
        return;
    }
    DrawParameters(Handle, ShaderParameters);
    if (ImGui::TreeNode("Dependencies"))
    {
        for (const PShaderDependency& Dependency : Shader.GetDependencies())
        {
            ImGui::TextUnformatted(Dependency.VirtualPath.CStr());
        }
        ImGui::TreePop();
    }
    for (const PShaderConstantBuffer& Buffer : Shader.GetReflection().ConstantBuffers)
    {
        DrawConstantBuffer(Buffer);
    }
    ImGui::TreePop();
}

const char* GetTypeName(PRenderGraphPassType Type)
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

const char* GetStateName(const PRenderGraphPassInfo& Pass)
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

// Such as "SceneColor, SceneDepth".
PString JoinNames(const PArray<PName>& Names)
{
    PString Text;
    for (const PName Name : Names)
    {
        Text += PString::Format("{}{}", Text.IsEmpty() ? "" : ", ", Name);
    }
    return Text;
}
}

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
        DrawShaders(Engine);
        DrawRenderGraph(Engine);
        DrawPassFiles(Engine);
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

void PDebugUi::DrawShaders(PEngine& Engine)
{
    PShaderLibrary& Library = Engine.GetShaderLibrary();
    const PPipelineCache& Cache = Engine.GetPipelineCache();
    ImGui::Text(
        "Shaders: %d%s, Pipelines: %d%s",
        Library.GetShaderCount(),
        FormatCounts(Library.GetCompilingCount(), Library.GetErrorCount()).CStr(),
        Cache.GetPipelineCount(),
        FormatCounts(0, Cache.GetErrorCount()).CStr());
    ImGui::Text("Shader compiles: %d, cache hits: %d", Library.GetCompileCount(), Library.GetCacheHitCount());

    bool bAutoApply = Library.IsAutoApply();
    if (ImGui::Checkbox("Auto Apply Shaders", &bAutoApply))
    {
        Library.SetAutoApply(bAutoApply);
        PSettings::SetBool(PSettingKeys::AutoApplyShaders, bAutoApply);
    }

    if (ImGui::Button("Recompile Shaders"))
    {
        Library.RecompileAll();
    }
    ImGui::SameLine();

    // The part after ### keeps the button the same while the count changes.
    const int32 PendingCount = Library.GetPendingCount();
    ImGui::BeginDisabled(PendingCount == 0);
    if (ImGui::Button(PString::Format("Apply Shaders ({})###ApplyShaders", PendingCount).CStr()))
    {
        Library.ApplyPending();
    }
    ImGui::EndDisabled();

    if (ImGui::CollapsingHeader("Shaders"))
    {
        for (const PShaderHandle Handle : Library.GetShaders())
        {
            if (!Library.GetShader(Handle).IsUsed())
            {
                continue;
            }
            ImGui::PushID(static_cast<int>(Handle.Index));
            DrawShader(Handle, Library.GetShader(Handle), Engine.GetShaderParameters());
            ImGui::PopID();
        }
    }
}

void PDebugUi::DrawRenderGraph(PEngine& Engine)
{
    if (!ImGui::CollapsingHeader("Render Graph"))
    {
        return;
    }

    PRenderGraphPool& Pool = Engine.GetRenderGraphPool();
    ImGui::Text("Passes: %d, Pooled textures: %d", Pool.GetPasses().Num(), Pool.GetTextureCount());
    if (ImGui::BeginTable("Passes", 8, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg))
    {
        ImGui::TableSetupColumn("On");
        ImGui::TableSetupColumn("Pass");
        ImGui::TableSetupColumn("Type");
        ImGui::TableSetupColumn("GPU ms");
        ImGui::TableSetupColumn("Reads");
        ImGui::TableSetupColumn("Writes");
        ImGui::TableSetupColumn("State");
        ImGui::TableSetupColumn("Origin");
        ImGui::TableHeadersRow();
        for (int32 Index = 0; Index < Pool.GetPasses().Num(); ++Index)
        {
            const PRenderGraphPassInfo& Pass = Pool.GetPasses()[Index];
            ImGui::TableNextColumn();
            ImGui::PushID(Index);
            bool bEnabled = Pool.IsPassEnabled(Pass.Name);
            if (ImGui::Checkbox("##Enabled", &bEnabled))
            {
                Pool.SetPassEnabled(Pass.Name, bEnabled);
            }
            ImGui::PopID();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(Pass.Name.ToString().CStr());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(GetTypeName(Pass.Type));
            ImGui::TableNextColumn();
            if (Pass.GpuMilliseconds >= 0.0f)
            {
                ImGui::Text("%.3f", Pass.GpuMilliseconds);
            }
            else
            {
                ImGui::TextUnformatted("-");
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(JoinNames(Pass.Reads).CStr());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(JoinNames(Pass.Writes).CStr());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(GetStateName(Pass));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(Pass.Origin.CStr());
        }
        ImGui::EndTable();
    }
    ImGui::Text("Total: %.3f ms", GetTotalGpuMilliseconds(Pool.GetPasses()));
}

void PDebugUi::DrawPassFiles(const PEngine& Engine)
{
    if (!ImGui::CollapsingHeader("Pass Files"))
    {
        return;
    }

    if (ImGui::BeginTable("Files", 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg))
    {
        ImGui::TableSetupColumn("Pass");
        ImGui::TableSetupColumn("Type");
        ImGui::TableSetupColumn("Hook");
        ImGui::TableSetupColumn("Order");
        ImGui::TableSetupColumn("Error");
        ImGui::TableHeadersRow();
        for (const PPassFileInfo& File : Engine.GetPassFiles().GetFiles())
        {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(File.Name.ToString().CStr());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(GetTypeName(File.Type));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(File.Hook.ToString().CStr());
            ImGui::TableNextColumn();
            ImGui::Text("%d", File.Order);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(File.Error.IsEmpty() ? "ok" : File.Error.CStr());
        }
        ImGui::EndTable();
    }
}

void PDebugUi::DrawShaderErrors(PEngine& Engine)
{
    const PShaderLibrary& Library = Engine.GetShaderLibrary();
    const PPipelineCache& Cache = Engine.GetPipelineCache();
    if (Library.GetErrorCount() == 0 && Cache.GetErrorCount() == 0)
    {
        return;
    }

    // The bottom right corner, next to the "Engine" window.
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const float Margin = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(
        ImVec2(
            Viewport->WorkPos.x + Viewport->WorkSize.x - Margin, Viewport->WorkPos.y + Viewport->WorkSize.y - Margin),
        ImGuiCond_FirstUseEver,
        ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(Viewport->WorkSize.x * 0.5f, Viewport->WorkSize.y * 0.4f), ImGuiCond_FirstUseEver);

    if (ImGui::Begin("Shader Errors", nullptr, ImGuiWindowFlags_HorizontalScrollbar))
    {
        for (const PShaderHandle Handle : Library.GetShaders())
        {
            const PShader& Shader = Library.GetShader(Handle);
            if (Shader.IsUsed() && !Shader.GetError().IsEmpty())
            {
                ImGui::SeparatorText(
                    PString::Format("{} ({})", Shader.GetDesc().VirtualPath, Shader.GetDesc().EntryPoint).CStr());
                ImGui::TextUnformatted(Shader.GetError().CStr());
            }
        }
        for (const PPipelineError& Error : Cache.GetErrors())
        {
            ImGui::SeparatorText(Error.PipelineName.CStr());
            ImGui::TextWrapped("%s", Error.Message.CStr());
        }
    }
    ImGui::End();
}
