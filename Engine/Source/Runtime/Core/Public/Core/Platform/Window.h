#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"

// Width and Height are the client area in physical pixels.
struct PWindowDesc
{
    PString Title = "Petri";
    int32 Width = 1280;
    int32 Height = 720;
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

    // Handles every pending message without waiting.
    void PumpMessages();

    // Sleeps until a message arrives.
    void WaitForMessage();

    bool IsOpen() const;
    bool IsMinimized() const;

    // Keep the last size while minimized.
    int32 GetWidth() const;
    int32 GetHeight() const;

    // 1.0 at 96 DPI.
    float GetDpiScale() const;

    // HWND.
    void* GetNativeHandle() const;

    // Sees every message before the window. Replaces the previous hook, and nullptr removes it.
    void SetMessageHook(PWindowMessageHook Hook, void* UserData);

private:
    class PMessageHandler;

    void* NativeHandle = nullptr;
    PWindowMessageHook MessageHook = nullptr;
    void* MessageHookUserData = nullptr;
    float DpiScale = 1.0f;
    int32 Width = 0;
    int32 Height = 0;
    bool bMinimized = false;
};
