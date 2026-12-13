#include "EditorWidget.h"

#include "Core/Containers/Array.h"

#include <cstring>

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
