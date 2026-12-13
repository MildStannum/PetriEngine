#pragma once

#include "Core/Containers/String.h"

#include <imgui.h>

// Widgets that the panels share.
class PEditorWidget
{
public:
    // ImGui::InputText() without a limit on the length. Returns true if the text changed.
    static bool TextField(const char* Label, PString& Text, ImGuiInputTextFlags Flags = 0);
};
