#include "DetailsPanel.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/MaterialData.h"
#include "Asset/MeshData.h"
#include "Core/Containers/String.h"
#include "Core/Math/Math.h"
#include "Core/Math/Transform.h"
#include "EditorActions.h"
#include "EditorSelection.h"
#include "EditorWidget.h"
#include "Launch/Engine.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/MeshComponent.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
// X, Y and Z are roll, pitch and yaw, applied in this order. A positive roll lowers the right side, a positive pitch
// raises the front, and a positive yaw turns to the right.
PQuaternion MakeRotation(const PVector3& Degrees)
{
    const PQuaternion Roll = PQuaternion::MakeFromAxisAngle(-PVector3::Forward, PMath::DegreesToRadians(Degrees.X));
    const PQuaternion Pitch = PQuaternion::MakeFromAxisAngle(-PVector3::Right, PMath::DegreesToRadians(Degrees.Y));
    const PQuaternion Yaw = PQuaternion::MakeFromAxisAngle(PVector3::Up, PMath::DegreesToRadians(Degrees.Z));
    return (Roll * Pitch * Yaw).GetNormalized();
}

// The pitch is -90 to 90.
PVector3 GetDegrees(const PQuaternion& Rotation)
{
    const PVector3 Forward = Rotation.GetForward();
    const PVector3 Right = Rotation.GetRight();
    const float Horizontal = std::hypot(Forward.X, Forward.Y);
    const float Pitch = std::atan2(Forward.Z, Horizontal);

    // Straight up or down, the yaw and the roll turn around the same axis. All of it goes to the yaw.
    constexpr float MinHorizontal = 1.0e-4f;
    const float Yaw = Horizontal > MinHorizontal ? std::atan2(Forward.Y, Forward.X) : std::atan2(-Right.X, Right.Y);
    const PQuaternion Unrolled = MakeRotation({0.0f, PMath::RadiansToDegrees(Pitch), PMath::RadiansToDegrees(Yaw)});
    const float Roll = std::atan2(-PVector3::Dot(Right, Unrolled.GetUp()), PVector3::Dot(Right, Unrolled.GetRight()));

    // Without the rounding errors, which would show as -0.000.
    const auto ToDegrees = [](float Radians)
    {
        const float Degrees = PMath::RadiansToDegrees(Radians);
        return PMath::IsNearlyEqual(Degrees, 0.0f) ? 0.0f : Degrees;
    };
    return {ToDegrees(Roll), ToDegrees(Pitch), ToDegrees(Yaw)};
}

// Returns true if the values changed.
bool DrawFloats(const char* Label, float* Values, int32 Count, float Speed)
{
    // A number that is typed in can be infinite.
    return ImGui::DragScalarN(Label, ImGuiDataType_Float, Values, Count, Speed, nullptr, nullptr, "%.3f") &&
           std::all_of(
               Values,
               Values + Count,
               [](float Value)
               {
                   return std::isfinite(Value);
               });
}

// Crosses the range in 500 pixels. Without one, a drag of 100 pixels about doubles the value.
float GetDragSpeed(const PFieldDisplay& Display, const float* Values, int32 Count)
{
    if (std::isfinite(Display.Min) && std::isfinite(Display.Max))
    {
        return (Display.Max - Display.Min) / 500.0f;
    }
    float Speed = 0.01f;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Speed = PMath::Max(Speed, PMath::Abs(Values[Index]) * 0.01f);
    }
    return Speed;
}

// The nearest value that fits.
int32 ToInt32(float Value)
{
    constexpr double Min = std::numeric_limits<int32>::min();
    constexpr double Max = std::numeric_limits<int32>::max();
    return static_cast<int32>(PMath::Clamp(static_cast<double>(Value), Min, Max));
}

// The format of ImGui for a number with the unit.
PString MakeFormat(const char* Number, const PFieldDisplay& Display)
{
    PString Format = Number;
    if (Display.bAngle)
    {
        Format += "\u00B0";
    }
    else if (!Display.Unit.IsEmpty())
    {
        Format += " ";
        for (const char Character : Display.Unit)
        {
            Format += Character == '%' ? PStringView("%%") : PStringView(&Character, 1);
        }
    }
    return Format;
}

// Returns true if the values changed. Clamps only what the user changes.
bool DrawNumbers(const char* Label, const PFieldDisplay& Display, float* Values, int32 Count)
{
    constexpr int32 MaxCount = 4;
    PE_ASSERT(Count <= MaxCount);
    float Shown[MaxCount] = {};
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Shown[Index] = Display.bAngle ? PMath::RadiansToDegrees(Values[Index]) : Values[Index];
    }
    float Edited[MaxCount] = {};
    std::copy_n(Shown, Count, Edited);
    if (!ImGui::DragScalarN(
            Label,
            ImGuiDataType_Float,
            Edited,
            Count,
            GetDragSpeed(Display, Shown, Count),
            &Display.Min,
            &Display.Max,
            MakeFormat("%.3f", Display).CStr(),
            ImGuiSliderFlags_AlwaysClamp))
    {
        return false;
    }
    bool bChanged = false;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        // A number that is typed in can be infinite.
        if (Edited[Index] != Shown[Index] && std::isfinite(Edited[Index]))
        {
            Values[Index] = Display.bAngle ? PMath::DegreesToRadians(Edited[Index]) : Edited[Index];
            bChanged = true;
        }
    }
    return bChanged;
}

// Call after a widget. Apply changes the scene, and is called if the widget changed its value.
template <typename FunctionType>
void ApplyEdit(PEditorActions& Actions, bool bChanged, FunctionType Apply)
{
    // Both are true when Tab goes from one part of the widget to the next.
    const bool bBegins = ImGui::IsItemActivated();
    const bool bEnds = ImGui::IsItemDeactivatedAfterEdit();
    if (bBegins && !bEnds)
    {
        Actions.BeginEdit();
    }
    if (bChanged)
    {
        Apply();
    }
    if (bEnds)
    {
        Actions.EndEdit();
    }
    if (bBegins && bEnds)
    {
        Actions.BeginEdit();
    }
}

// Returns true if another asset, or none, was chosen.
bool DrawAsset(const char* Label, const PAssetRegistry& Registry, PName Type, PGuid& Guid)
{
    const PAssetInfo* Current = Registry.Find(Guid);
    const PString Missing = Guid.ToString() + " (missing)";
    const char* Preview = Current ? Current->Name.CStr() : (Guid.IsValid() ? Missing.CStr() : "None");
    if (!ImGui::BeginCombo(Label, Preview, ImGuiComboFlags_HeightLarge))
    {
        return false;
    }
    const PGuid Old = Guid;
    if (ImGui::Selectable("None", !Old.IsValid()))
    {
        Guid = PGuid();
    }
    for (const PAssetInfo& Info : Registry.GetAssets(Type))
    {
        // Assets of different files can have the same name.
        ImGui::PushID(Info.VirtualPath.CStr());
        if (ImGui::Selectable(Info.Name.CStr(), Info.Guid == Old))
        {
            Guid = Info.Guid;
        }
        ImGui::SetItemTooltip("%s", Info.VirtualPath.CStr());
        ImGui::PopID();
    }
    ImGui::EndCombo();
    return Guid != Old;
}

// The slots of the mesh in the same component.
PArray<PString> GetMaterialSlots(PEngine& Engine, const uint8* Component, int32 TypeIndex)
{
    PArray<PString> Slots;
    for (const PComponentField& Field : PComponentRegistry::GetFields(TypeIndex))
    {
        if (Field.Type != PFieldType::Asset || Field.AssetType != PMeshData::TypeName)
        {
            continue;
        }
        const PGuid& Guid = *reinterpret_cast<const PGuid*>(Component + Field.Offset);
        const PMeshAssetHandle Mesh = Guid.IsValid() ? Engine.GetAssetManager().LoadMesh(Guid) : PMeshAssetHandle();
        if (!Mesh.IsValid())
        {
            continue;
        }
        for (const PMeshSection& Section : Engine.GetAssetManager().GetMesh(Mesh).Sections)
        {
            if (!Slots.Contains(Section.MaterialSlot))
            {
                Slots.Add(Section.MaterialSlot);
            }
        }
    }
    return Slots;
}
}

void PDetailsPanel::Draw(PEngine& Engine, const PEditorSelection& Selection, PEditorActions& Actions, bool& bOpen)
{
    const PEntityHandle Selected = Selection.Get(Engine.GetScene());
    if (Entity != Selected)
    {
        Entity = Selected;
        Rotations.Clear();
    }

    const ImVec2 WorkPos = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 WorkSize = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowPos(
        ImVec2(WorkPos.x + WorkSize.x * 0.7f, WorkPos.y + WorkSize.y * 0.45f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(WorkSize.x * 0.25f, WorkSize.y * 0.5f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(Title, &bOpen))
    {
        if (Entity.IsValid())
        {
            // The names are in the rest of the line.
            ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.65f);
            ImGui::PushID(static_cast<int>(Entity.Index));
            DrawName(Engine, Actions);
            DrawTransform(Engine, Actions);
            for (int32 TypeIndex = 0; TypeIndex < PComponentRegistry::Num(); ++TypeIndex)
            {
                if (Engine.GetScene().FindComponent(Entity, TypeIndex) && !DrawComponent(Engine, Actions, TypeIndex))
                {
                    Actions.RemoveComponent(Engine, Entity, TypeIndex);
                }
            }
            DrawAddComponent(Engine, Actions);
            ImGui::PopID();
            ImGui::PopItemWidth();
        }
        else
        {
            ImGui::TextDisabled("No entity is selected.");
        }
    }
    ImGui::End();
}

void PDetailsPanel::DrawName(PEngine& Engine, PEditorActions& Actions)
{
    PString Name = Engine.GetScene().GetName(Entity);
    ApplyEdit(
        Actions,
        PEditorWidget::TextField("Name", Name),
        [this, &Engine, &Actions, &Name]
        {
            Actions.SetName(Engine, Entity, Name);
        });
}

void PDetailsPanel::DrawTransform(PEngine& Engine, PEditorActions& Actions)
{
    PTransform Transform = Engine.GetScene().GetTransform(Entity);
    const auto Finish = [this, &Engine, &Actions, &Transform](bool bChanged)
    {
        ApplyEdit(
            Actions,
            bChanged,
            [this, &Engine, &Actions, &Transform]
            {
                Actions.SetTransform(Engine, Entity, Transform);
            });

        // Drops a value that was not accepted.
        Transform = Engine.GetScene().GetTransform(Entity);
    };
    Finish(DrawFloats("Location", &Transform.Translation.X, 3, 1.0f));
    Finish(DrawRotation("Rotation", IndexNone, IndexNone, Transform.Rotation));
    Finish(DrawFloats("Scale", &Transform.Scale.X, 3, 0.01f));
}

bool PDetailsPanel::DrawComponent(PEngine& Engine, PEditorActions& Actions, int32 TypeIndex)
{
    bool bKeep = true;
    ImGui::PushID(TypeIndex);
    const bool bFieldsOpen = ImGui::CollapsingHeader(
        PComponentRegistry::GetName(TypeIndex).ToString().CStr(), ImGuiTreeNodeFlags_DefaultOpen);
    if (ImGui::BeginPopupContextItem("ComponentMenu"))
    {
        bKeep = !ImGui::MenuItem("Remove", nullptr, false, Actions.CanRemoveComponent(Engine, Entity, TypeIndex));
        ImGui::EndPopup();
    }
    if (bFieldsOpen)
    {
        for (int32 FieldIndex = 0; FieldIndex < PComponentRegistry::GetFields(TypeIndex).Num(); ++FieldIndex)
        {
            // A field can have the name of its component.
            ImGui::PushID(FieldIndex);
            DrawField(Engine, Actions, TypeIndex, FieldIndex);
            ImGui::PopID();
        }
    }
    ImGui::PopID();
    return bKeep;
}

void PDetailsPanel::DrawField(PEngine& Engine, PEditorActions& Actions, int32 TypeIndex, int32 FieldIndex)
{
    const PComponentField& Field = PComponentRegistry::GetFields(TypeIndex)[FieldIndex];
    const auto* Component = static_cast<const uint8*>(Engine.GetScene().FindComponent(Entity, TypeIndex));
    const void* Value = Component + Field.Offset;
    const char* Label = Field.Name.ToString().CStr();

    // NewValue is a copy, because only the actions change the scene.
    const auto Finish = [this, &Engine, &Actions, TypeIndex, FieldIndex](bool bChanged, const void* NewValue)
    {
        ApplyEdit(
            Actions,
            bChanged,
            [&]
            {
                Actions.SetField(Engine, Entity, TypeIndex, FieldIndex, NewValue);
            });
    };
    const auto DrawFloatField = [Label, &Field, &Finish](auto NewValue, int32 Count)
    {
        Finish(DrawNumbers(Label, Field.Display, reinterpret_cast<float*>(&NewValue), Count), &NewValue);
    };

    switch (Field.Type)
    {
        case PFieldType::Bool:
        {
            bool bValue = *static_cast<const bool*>(Value);
            Finish(ImGui::Checkbox(Label, &bValue), &bValue);
            break;
        }
        case PFieldType::Int32:
        {
            int32 Number = *static_cast<const int32*>(Value);
            const float NumberAsFloat = static_cast<float>(Number);
            const float Speed = PMath::Max(0.1f, GetDragSpeed(Field.Display, &NumberAsFloat, 1));
            const int32 Min = ToInt32(std::ceil(Field.Display.Min));
            const int32 Max = ToInt32(std::floor(Field.Display.Max));
            const PString Format = MakeFormat("%d", Field.Display);
            Finish(
                ImGui::DragScalar(
                    Label, ImGuiDataType_S32, &Number, Speed, &Min, &Max, Format.CStr(), ImGuiSliderFlags_AlwaysClamp),
                &Number);
            break;
        }
        case PFieldType::Float:
            DrawFloatField(*static_cast<const float*>(Value), 1);
            break;
        case PFieldType::Vector2:
            DrawFloatField(*static_cast<const PVector2*>(Value), 2);
            break;
        case PFieldType::Vector3:
            DrawFloatField(*static_cast<const PVector3*>(Value), 3);
            break;
        case PFieldType::Vector4:
            DrawFloatField(*static_cast<const PVector4*>(Value), 4);
            break;
        case PFieldType::Quaternion:
        {
            PQuaternion Rotation = *static_cast<const PQuaternion*>(Value);
            Finish(DrawRotation(Label, TypeIndex, FieldIndex, Rotation), &Rotation);
            break;
        }
        case PFieldType::Color:
        {
            PLinearColor Color = *static_cast<const PLinearColor*>(Value);
            constexpr ImGuiColorEditFlags Flags = ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float |
                                                  ImGuiColorEditFlags_AlphaBar;
            Finish(ImGui::ColorEdit4(Label, &Color.R, Flags), &Color);
            break;
        }
        case PFieldType::String:
        {
            PString Text = *static_cast<const PString*>(Value);
            Finish(PEditorWidget::TextField(Label, Text), &Text);
            break;
        }
        case PFieldType::Asset:
        {
            PGuid Guid = *static_cast<const PGuid*>(Value);
            if (DrawAsset(Label, Engine.GetAssetRegistry(), Field.AssetType, Guid))
            {
                Actions.SetField(Engine, Entity, TypeIndex, FieldIndex, &Guid);
            }
            break;
        }
        case PFieldType::MaterialOverrides:
            DrawMaterials(Engine, Actions, TypeIndex, FieldIndex);
            break;
    }
}

void PDetailsPanel::DrawMaterials(PEngine& Engine, PEditorActions& Actions, int32 TypeIndex, int32 FieldIndex)
{
    const PComponentField& Field = PComponentRegistry::GetFields(TypeIndex)[FieldIndex];
    const auto* Component = static_cast<const uint8*>(Engine.GetScene().FindComponent(Entity, TypeIndex));
    PArray<PMaterialOverride> Overrides = *reinterpret_cast<const PArray<PMaterialOverride>*>(Component + Field.Offset);

    // The overrides of the mesh that was there before stay in the list, so that they can be removed.
    PArray<PString> Slots = GetMaterialSlots(Engine, Component, TypeIndex);
    const int32 MeshSlotCount = Slots.Num();
    for (const PMaterialOverride& Override : Overrides)
    {
        if (!Slots.Contains(Override.Slot))
        {
            Slots.Add(Override.Slot);
        }
    }
    if (Slots.IsEmpty())
    {
        return;
    }

    ImGui::SeparatorText(Field.Name.ToString().CStr());
    for (int32 SlotIndex = 0; SlotIndex < Slots.Num(); ++SlotIndex)
    {
        const PString& Slot = Slots[SlotIndex];
        int32 OverrideIndex = IndexNone;
        for (int32 Index = Overrides.Num() - 1; Index >= 0; --Index)
        {
            OverrideIndex = Overrides[Index].Slot == Slot ? Index : OverrideIndex;
        }

        PGuid Material = OverrideIndex != IndexNone ? Overrides[OverrideIndex].Material : PGuid();
        const PString Label = PString::Format(
            "{}{}", Slot.IsEmpty() ? "(unnamed)" : Slot, SlotIndex < MeshSlotCount ? "" : " (not in the mesh)");
        ImGui::PushID(SlotIndex);
        const bool bChanged = DrawAsset(Label.CStr(), Engine.GetAssetRegistry(), PMaterialData::TypeName, Material);
        ImGui::PopID();
        if (!bChanged)
        {
            continue;
        }
        if (OverrideIndex == IndexNone)
        {
            Overrides.Add({Slot, Material});
        }
        else if (Material.IsValid())
        {
            Overrides[OverrideIndex].Material = Material;
        }
        else
        {
            Overrides.RemoveAt(OverrideIndex);
        }
        Actions.SetField(Engine, Entity, TypeIndex, FieldIndex, &Overrides);
        break;
    }
}

void PDetailsPanel::DrawAddComponent(PEngine& Engine, PEditorActions& Actions)
{
    ImGui::Separator();
    if (ImGui::Button("Add Component"))
    {
        ImGui::OpenPopup("AddComponent");
    }
    if (!ImGui::BeginPopup("AddComponent"))
    {
        return;
    }
    for (int32 TypeIndex = 0; TypeIndex < PComponentRegistry::Num(); ++TypeIndex)
    {
        if (!Engine.GetScene().FindComponent(Entity, TypeIndex) &&
            ImGui::MenuItem(PComponentRegistry::GetName(TypeIndex).ToString().CStr()))
        {
            Actions.AddComponent(Engine, Entity, TypeIndex);
        }
    }
    ImGui::EndPopup();
}

bool PDetailsPanel::DrawRotation(const char* Label, int32 TypeIndex, int32 FieldIndex, PQuaternion& Rotation)
{
    PEditedRotation* Edited = nullptr;
    for (PEditedRotation& Item : Rotations)
    {
        if (Item.TypeIndex == TypeIndex && Item.FieldIndex == FieldIndex)
        {
            Edited = &Item;
        }
    }
    if (!Edited)
    {
        Edited = &Rotations.Emplace();
        Edited->TypeIndex = TypeIndex;
        Edited->FieldIndex = FieldIndex;
    }
    if (Edited->Rotation != Rotation)
    {
        Edited->Degrees = GetDegrees(Rotation);
        Edited->Rotation = Rotation;
    }

    PVector3 Degrees = Edited->Degrees;
    if (!DrawFloats(Label, &Degrees.X, 3, 0.5f))
    {
        return false;
    }
    Rotation = MakeRotation(Degrees);
    Edited->Degrees = Degrees;
    Edited->Rotation = Rotation;
    return true;
}
