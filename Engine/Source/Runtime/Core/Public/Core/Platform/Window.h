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

    // HWND.
    void* GetNativeHandle() const;

private:
    class PMessageHandler;

    void* NativeHandle = nullptr;
    int32 Width = 0;
    int32 Height = 0;
    bool bMinimized = false;
};
