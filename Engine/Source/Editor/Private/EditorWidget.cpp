#include "EditorWidget.h"

#include "Core/Containers/Array.h"
#include "Core/Misc/Guid.h"

#include <cstring>

namespace
{
constexpr const char* AssetPayloadName = "Asset";

struct PAssetPayload
{
    PGuid Guid;
    PName Type;
};
}

bool PEditorWidget::TextField(const char* Label, PString& Text, ImGuiInputTextFlags Flags)
{
    PArray<char> Buffer;
    Buffer.SetNum(Text.Length() + 1);
    std::memcpy(Buffer.GetData(), Text.CStr(), Buffer.Num());

    const ImGuiInputTextCallback Resize = [](ImGuiInputTextCallbackData* Data)
    {
        PArray<char>& Target = *static_cast<PArray<char>*>(Data->UserData);
        Target.SetNum(Data->BufTextLen + 1);
        Data->Buf = Target.GetData();
        return 0;
    };
    const bool bChanged = ImGui::InputText(
        Label, Buffer.GetData(), Buffer.Num(), Flags | ImGuiInputTextFlags_CallbackResize, Resize, &Buffer);
    if (bChanged)
    {
        Text = Buffer.GetData();
    }
    return bChanged;
}

bool PEditorWidget::BeginDialog(const char* Title)
{
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    return ImGui::BeginPopupModal(Title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
}

void PEditorWidget::DragAsset(PName Type, const PGuid& Guid, const PString& Name)
{
    if (!ImGui::BeginDragDropSource())
    {
        return;
    }
    const PAssetPayload Asset = {Guid, Type};
    ImGui::SetDragDropPayload(AssetPayloadName, &Asset, sizeof(Asset));
    ImGui::Text("%s (%s)", Name.CStr(), Type.ToString().CStr());
    ImGui::EndDragDropSource();
}

bool PEditorWidget::DropAsset(PName Type, PGuid& OutGuid)
{
    const ImGuiPayload* Payload = ImGui::GetDragDropPayload();
    if (!Payload || !Payload->IsDataType(AssetPayloadName))
    {
        return false;
    }
    PAssetPayload Asset;
    std::memcpy(&Asset, Payload->Data, sizeof(Asset));
    if (!(Asset.Type == Type) || !ImGui::BeginDragDropTarget())
    {
        return false;
    }
    const bool bDropped = ImGui::AcceptDragDropPayload(AssetPayloadName) != nullptr;
    ImGui::EndDragDropTarget();
    if (bDropped)
    {
        OutGuid = Asset.Guid;
    }
    return bDropped;
}
