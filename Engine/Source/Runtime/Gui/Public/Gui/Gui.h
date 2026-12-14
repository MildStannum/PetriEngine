#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "RHI/Texture.h"

class PCommandList;
class PDevice;
class PPath;
class PWindow;

// Connects ImGui to the window and the device. Destroy it before both.
class PGui
{
public:
    // In pixels at 100% DPI scale.
    static constexpr float FontSize = 16.0f;

    // Line height per em of Noto Sans KR divided by that of Inter. ImGui sizes fonts by line height, not by em.
    static constexpr float KoreanFontScale = 1.20f;

    PGui(PWindow& Window, PDevice& Device);
    ~PGui();

    PGui(const PGui&) = delete;
    PGui& operator=(const PGui&) = delete;

    // Keeps the layout in this file of the Saved directory instead of ImGui.ini. Call it before the first BeginFrame().
    void SetLayoutFile(PStringView FileName);

    // Neither reads nor writes a layout. Call it before the first BeginFrame().
    void DisableLayoutFile();

    // ImGui and ImGuizmo functions can be called from here until Render(), on the thread that runs the frames.
    // Skip both calls while the window is minimized.
    void BeginFrame();

    // Every BeginFrame() needs this call. Target is a back buffer in the RenderTarget state.
    // Resets the bindings of the command list, see PCommandList::ResetBindings().
    void Render(PCommandList& CommandList, PTextureHandle Target);

    // True while ImGui uses the mouse (the cursor is over an ImGui window or a widget is being dragged)
    // or the keyboard (a text field has focus).
    bool WantsMouse() const;
    bool WantsKeyboard() const;

    // While disabled, ImGui ignores the mouse and the keyboard, and the focused text field loses focus.
    void SetInputEnabled(bool bEnabled);

    // For ImGui::Image(). The texture must be in the ShaderResource state when Render() is called.
    uint64 GetTextureId(PTextureHandle Texture) const;

private:
    void LoadFonts();

    // Merged fonts only add the glyphs that the fonts before them lack.
    bool AddFont(const PPath& Path, bool bMerge, float Scale = 1.0f);
    void ApplyDpiScale();

    PWindow& Window;
    PDevice& Device;

    // ImGui keeps pointers to these.
    PString LayoutFile;
    PArray<PArray<uint8>> FontFiles;
    float DpiScale = 0.0f;
};
