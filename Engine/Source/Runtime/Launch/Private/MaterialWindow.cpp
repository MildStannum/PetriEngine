#include "MaterialWindow.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/TextureData.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Launch/Engine.h"
#include "Launch/LaunchLog.h"
#include "ParameterWidget.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ShaderParameterValues.h"
#include "Renderer/Renderer.h"

#include <iterator>

namespace
{
const PMaterialValue* FindValue(const PMaterialAsset& Asset, const PString& Name)
{
    for (const PMaterialValue& Value : Asset.Values)
    {
        if (Value.Name == Name)
        {
            return &Value;
        }
    }
    return nullptr;
}

const char* GetName(PShaderDefaultTexture Texture)
{
    switch (Texture)
    {
        case PShaderDefaultTexture::White:
            return "White";
        case PShaderDefaultTexture::Black:
            return "Black";
        case PShaderDefaultTexture::Normal:
            return "Normal";
    }
    return "";
}

double ToNumber(PShaderBaseType Type, const uint8* Component)
{
    const PJsonValue Json = PParameterWidget::ComponentToJson(Type, Component);

    // The shortest decimal of a float, because people read the file.
    return Type == PShaderBaseType::Bool ? (Json.GetBool() ? 1.0 : 0.0) : Json.GetNumber();
}
}

void PMaterialWindow::DrawSelectable(const PAssetManager& Manager, const PAssetInfo& Info)
{
    const PMaterialAssetHandle Handle = Manager.FindMaterial(Info.Guid);
    const bool bEdited = Handle.IsValid() && IsEdited(Manager.GetMaterial(Handle));
    const PString Label = PString::Format("{0}{1}###{0}", Info.VirtualPath, bEdited ? " *" : "");
    if (ImGui::Selectable(Label.CStr(), Selected == Info.Guid, ImGuiSelectableFlags_SpanAllColumns))
    {
        Selected = Info.Guid;
    }
}

void PMaterialWindow::Draw(PEngine& Engine)
{
    if (!Selected.IsValid())
    {
        return;
    }

    PAssetManager& Manager = Engine.GetAssetManager();
    const PMaterialAssetHandle Handle = Manager.LoadMaterial(Selected);
    const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Selected);
    const bool bEdited = Handle.IsValid() && IsEdited(Manager.GetMaterial(Handle));

    // The top left corner, away from the "Engine" window.
    const ImGuiViewport* Viewport = ImGui::GetMainViewport();
    const float Margin = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(Viewport->WorkPos.x + Margin, Viewport->WorkPos.y + Margin), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(Viewport->WorkSize.x * 0.5f, Viewport->WorkSize.y * 0.5f), ImGuiCond_FirstUseEver);

    bool bOpen = true;
    const PString Name = Info ? Info->Name : Selected.ToString();
    const PString Title = PString::Format("Material: {}{}###Material", Name, bEdited ? " *" : "");
    if (ImGui::Begin(Title.CStr(), &bOpen))
    {
        if (Handle.IsValid())
        {
            DrawButtons(Manager, Handle, Info);
            DrawShadingModel(Engine, Handle);
            DrawRenderStates(Manager, Handle);
            DrawValues(Engine, Handle);
        }
        else
        {
            ImGui::TextUnformatted("The material could not be loaded.");
        }
    }
    ImGui::End();
    if (!bOpen)
    {
        Selected = PGuid();
    }
}

bool PMaterialWindow::IsEdited(const PMaterialAsset& Asset) const
{
    const uint32* Revision = EditedRevisions.Find(Asset.Guid);
    return Revision && *Revision == Asset.Revision;
}

void PMaterialWindow::MarkEdited(const PMaterialAsset& Asset)
{
    EditedRevisions.Add(Asset.Guid, Asset.Revision);
}

void PMaterialWindow::DrawButtons(PAssetManager& Manager, PMaterialAssetHandle Handle, const PAssetInfo* Info)
{
    const PMaterialAsset& Asset = Manager.GetMaterial(Handle);
    const bool bHasFile = Info && !Info->SourcePath.IsEmpty();
    ImGui::TextUnformatted(Asset.Surface.CStr());
    ImGui::BeginDisabled(!bHasFile || !IsEdited(Asset));
    if (ImGui::Button("Save"))
    {
        const PResult<void> Saved = Manager.SaveMaterial(Handle);
        if (Saved.IsOk())
        {
            EditedRevisions.Remove(Asset.Guid);
        }
        else
        {
            PE_LOG(LogLaunch, Error, "Failed to save {}: {}", Info->VirtualPath, Saved.GetError());
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Revert"))
    {
        Manager.RevertMaterial(Handle);
    }
    ImGui::EndDisabled();
    if (!bHasFile)
    {
        ImGui::SameLine();
        ImGui::TextUnformatted(Info ? "Made by code" : "The asset is missing");
    }
    ImGui::Separator();
}

void PMaterialWindow::DrawShadingModel(PEngine& Engine, PMaterialAssetHandle Handle)
{
    PAssetManager& Manager = Engine.GetAssetManager();
    const PRenderer& Renderer = Engine.GetRenderer();
    const PMaterialAsset& Asset = Manager.GetMaterial(Handle);
    const bool bRegistered = Renderer.HasShadingModel(Asset.ShadingModel);
    const PString Preview = PString::Format("{}{}", Asset.ShadingModel, bRegistered ? "" : " (not registered)");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
    if (!ImGui::BeginCombo("Shading Model", Preview.CStr()))
    {
        return;
    }
    for (const PShadingModel& Model : Renderer.GetShadingModels())
    {
        const bool bSelected = Model.Name == Asset.ShadingModel;
        if (ImGui::Selectable(Model.Name.CStr(), bSelected) && !bSelected)
        {
            Manager.SetMaterialShadingModel(Handle, Model.Name);
            MarkEdited(Asset);
        }
    }
    ImGui::EndCombo();
}

void PMaterialWindow::DrawRenderStates(PAssetManager& Manager, PMaterialAssetHandle Handle)
{
    const PMaterialAsset& Asset = Manager.GetMaterial(Handle);
    constexpr int32 NameCount = static_cast<int32>(std::size(PMaterialData::BlendModeNames));
    int32 BlendMode = static_cast<int32>(Asset.BlendMode);
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
    if (ImGui::Combo("Blend Mode", &BlendMode, PMaterialData::BlendModeNames, NameCount))
    {
        Manager.SetMaterialBlendMode(Handle, static_cast<PBlendMode>(BlendMode));
        MarkEdited(Asset);
    }
    if (Asset.BlendMode == PBlendMode::Masked)
    {
        float AlphaCutoff = Asset.AlphaCutoff;
        if (ImGui::SliderFloat("Alpha Cutoff", &AlphaCutoff, 0.0f, 1.0f))
        {
            Manager.SetMaterialAlphaCutoff(Handle, AlphaCutoff);
            MarkEdited(Asset);
        }
    }
    ImGui::PopItemWidth();

    bool bTwoSided = Asset.bTwoSided;
    if (ImGui::Checkbox("Two Sided", &bTwoSided))
    {
        Manager.SetMaterialTwoSided(Handle, bTwoSided);
        MarkEdited(Asset);
    }
}

void PMaterialWindow::DrawValues(PEngine& Engine, PMaterialAssetHandle Handle)
{
    PAssetManager& Manager = Engine.GetAssetManager();
    const PMaterialAsset& Asset = Manager.GetMaterial(Handle);
    const PShader* Shader = Engine.GetRenderer().FindSurfaceShader(Asset.Surface);
    if (!Shader)
    {
        ImGui::TextWrapped("Only materials that the scene uses can be edited.");
        return;
    }
    if (!Shader->HasBytecode())
    {
        ImGui::TextWrapped("The shader of the surface is not compiled.");
        return;
    }

    // Removed after the loops, because they read the values.
    PString RemovedName;

    // The button and the name are in the rest of the line.
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
    const PArray<PShaderParameter>& Parameters = Shader->GetReflection().Parameters;
    for (const PShaderParameter& Parameter : Parameters)
    {
        const PString& Name = Parameter.Variable.Name;
        ImGui::PushID(Name.CStr());
        ImGui::BeginDisabled(!FindValue(Asset, Name));
        if (ImGui::Button("Reset"))
        {
            RemovedName = Name;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (Parameter.Kind == PShaderParameterKind::Texture)
        {
            DrawTexture(Engine, Handle, Parameter);
        }
        else
        {
            DrawNumbers(Manager, Handle, Parameter);
        }
        ImGui::PopID();
    }

    ImGui::PopItemWidth();

    bool bHeader = false;
    for (const PMaterialValue& Value : Asset.Values)
    {
        if (PShaderParameterValues::Find(Parameters, Value.Name))
        {
            continue;
        }
        if (!bHeader)
        {
            ImGui::SeparatorText("Not in the surface");
            bHeader = true;
        }
        ImGui::PushID(Value.Name.CStr());
        if (ImGui::Button("Remove"))
        {
            RemovedName = Value.Name;
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(Value.Name.CStr());
        ImGui::PopID();
    }
    if (!RemovedName.IsEmpty())
    {
        Manager.RemoveMaterialValue(Handle, RemovedName);
        MarkEdited(Asset);
    }
}

void PMaterialWindow::DrawNumbers(
    PAssetManager& Manager, PMaterialAssetHandle Handle, const PShaderParameter& Parameter)
{
    const PMaterialAsset& Asset = Manager.GetMaterial(Handle);
    const PShaderVariable& Variable = Parameter.Variable;
    const PMaterialValue* Value = FindValue(Asset, Variable.Name);
    const bool bMatches = Value && PShaderParameterValues::IsMatch(Parameter, Value->Components);
    PArray<uint8> Bytes;
    Bytes.SetNum(static_cast<int32>(Variable.Offset + Variable.Size));
    PShaderParameterValues::Write(Bytes, Variable, bMatches ? Value->Components : Parameter.Default);
    uint8* Data = Bytes.GetData() + Variable.Offset;
    if (!PParameterWidget::Draw(Parameter, Data))
    {
        return;
    }

    PArray<double> Components;
    for (int32 Index = 0; Index < Variable.Columns; ++Index)
    {
        Components.Add(ToNumber(Variable.BaseType, Data + Index * sizeof(uint32)));
    }
    Manager.SetMaterialValue(Handle, Variable.Name, Components.GetData(), Components.Num());
    MarkEdited(Asset);
}

void PMaterialWindow::DrawTexture(PEngine& Engine, PMaterialAssetHandle Handle, const PShaderParameter& Parameter)
{
    PAssetManager& Manager = Engine.GetAssetManager();
    const PAssetRegistry& Registry = Engine.GetAssetRegistry();
    const PMaterialAsset& Asset = Manager.GetMaterial(Handle);
    const PMaterialValue* Value = FindValue(Asset, Parameter.Variable.Name);
    const PGuid Current = Value ? Value->Texture.Guid : PGuid();
    const PAssetInfo* CurrentInfo = Registry.Find(Current);
    PString Preview = GetName(Parameter.DefaultTexture);
    if (CurrentInfo)
    {
        Preview = CurrentInfo->VirtualPath;
    }
    else if (Current.IsValid())
    {
        Preview = PString::Format("{} (missing)", Value->Texture.Path);
    }
    if (!ImGui::BeginCombo(Parameter.Variable.Name.CStr(), Preview.CStr(), ImGuiComboFlags_HeightLarge))
    {
        return;
    }

    if (ImGui::IsWindowAppearing())
    {
        TextureFilter.Clear();
        ImGui::SetKeyboardFocusHere();
    }
    TextureFilter.Draw("Filter");
    for (const PAssetInfo& Info : Registry.GetAssets(PTextureData::TypeName))
    {
        if (TextureFilter.PassFilter(Info.VirtualPath.CStr()) &&
            ImGui::Selectable(Info.VirtualPath.CStr(), Info.Guid == Current))
        {
            Manager.SetMaterialTexture(Handle, Parameter.Variable.Name, Info.Guid);
            MarkEdited(Asset);
        }
    }
    ImGui::EndCombo();
}
