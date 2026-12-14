#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Path.h"
#include "Core/Platform/Input.h"

// Width and Height are the client area in physical pixels.
struct PWindowDesc
{
    PString Title = "Petri";
    int32 Width = 1280;
    int32 Height = 720;

    // Opens next to the monitors, without focus and without a button in the task bar.
    bool bOffScreen = false;
};

// Files and directories that the user dragged from another program, such as the Explorer, and dropped on the window.
struct PFileDrop
{
    PArray<PPath> Paths;

    // In the client area.
    PVector2 Position;
};

// Returns true if it handled the message. The window then skips its own handling.
using PWindowMessageHook = bool (*)(void* UserData, void* NativeHandle, uint32 Message, uint64 WParam, int64 LParam);

class PWindow
{
public:
    explicit PWindow(const PWindowDesc& Desc);
    ~PWindow();

    PWindow(const PWindow&) = delete;
    PWindow& operator=(const PWindow&) = delete;

    // Handles every pending message without waiting. Starts a new frame of GetInput().
    void PumpMessages();

    // Sleeps until a message arrives.
    void WaitForMessage();

    bool IsOpen() const;
    bool IsMinimized() const;

    // Back from minimized.
    void Restore();

    // Whether the user tried to close the window since the last call. Only Close() closes it.
    bool ConsumeCloseRequest();
    void Close();

    // Off at first. The cursor shows whether the window takes files.
    void SetFileDropEnabled(bool bEnabled);

    // The drops since the last call.
    PArray<PFileDrop> ConsumeFileDrops();

    const PString& GetTitle() const;
    void SetTitle(PStringView InTitle);

    // Keep the last size while minimized.
    int32 GetWidth() const;
    int32 GetHeight() const;

    // 1.0 at 96 DPI.
    float GetDpiScale() const;

    // Includes the input that the message hook handled.
    const PInput& GetInput() const;

    // Hides the cursor and keeps it where it is. Releasing shows it at the same place.
    // Released when the window loses focus.
    void SetMouseCaptured(bool bCaptured);
    bool IsMouseCaptured() const;

    // HWND.
    void* GetNativeHandle() const;

    // Sees every message before the window. Replaces the previous hook, and nullptr removes it.
    void SetMessageHook(PWindowMessageHook Hook, void* UserData);

private:
    class PMessageHandler;

    void* NativeHandle = nullptr;
    PString Title;
    PWindowMessageHook MessageHook = nullptr;
    void* MessageHookUserData = nullptr;
    float DpiScale = 1.0f;
    int32 Width = 0;
    int32 Height = 0;
    bool bMinimized = false;
    bool bCloseRequested = false;
    bool bMouseCaptured = false;
    PArray<PFileDrop> FileDrops;
    PInput Input;
};
