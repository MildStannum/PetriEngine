#pragma once

#include "Core/Containers/String.h"
#include "Core/Misc/Name.h"

#include <imgui.h>

struct PGuid;

// Widgets that the panels share.
class PEditorWidget
{
public:
    // ImGui::InputText() without a limit on the length. Returns true if the text changed.
    static bool TextField(const char* Label, PString& Text, ImGuiInputTextFlags Flags = 0);

    // ImGui::BeginPopupModal() in the middle of the window.
    static bool BeginDialog(const char* Title);

    // Lets the user drag the asset from the last item.
    static void DragAsset(PName Type, const PGuid& Guid, const PString& Name);

    // Lets the user drop assets of the type on the last item. Returns true if one was dropped.
    static bool DropAsset(PName Type, PGuid& OutGuid);
};
