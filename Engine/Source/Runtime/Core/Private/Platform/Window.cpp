#include "Core/Platform/Window.h"

#include "Core/Containers/WideString.h"
#include "Core/Log.h"

#include <Windows.h>

namespace
{
float ToDpiScale(uint32 Dpi)
{
    return static_cast<float>(Dpi) / USER_DEFAULT_SCREEN_DPI;
}
}

class PWindow::PMessageHandler
{
public:
    static LRESULT CALLBACK Handle(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam)
    {
        if (Message == WM_NCCREATE)
        {
            const CREATESTRUCTW* Create = reinterpret_cast<const CREATESTRUCTW*>(LParam);
            SetWindowLongPtrW(Handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(Create->lpCreateParams));
        }

        PWindow* Window = reinterpret_cast<PWindow*>(GetWindowLongPtrW(Handle, GWLP_USERDATA));
        if (Window)
        {
            if (Window->MessageHook &&
                Window->MessageHook(Window->MessageHookUserData, Handle, Message, WParam, LParam))
            {
                // WM_SETCURSOR needs TRUE to keep the cursor of the hook.
                return TRUE;
            }

            switch (Message)
            {
                case WM_SIZE:
                    Window->bMinimized = WParam == SIZE_MINIMIZED;
                    if (!Window->bMinimized)
                    {
                        Window->Width = LOWORD(LParam);
                        Window->Height = HIWORD(LParam);
                    }
                    return 0;
                case WM_DPICHANGED:
                {
                    Window->DpiScale = ToDpiScale(LOWORD(WParam));
                    const RECT* Suggested = reinterpret_cast<const RECT*>(LParam);
                    SetWindowPos(
                        Handle,
                        nullptr,
                        Suggested->left,
                        Suggested->top,
                        Suggested->right - Suggested->left,
                        Suggested->bottom - Suggested->top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
                    return 0;
                }
                case WM_SYSCOMMAND:
                    // The menu loop of a tapped Alt or F10 would block the frame loop. Alt+Space still opens the menu.
                    if ((WParam & 0xFFF0) == SC_KEYMENU && LParam != ' ')
                    {
                        return 0;
                    }
                    break;
                case WM_CLOSE:
                    DestroyWindow(Handle);
                    return 0;
                case WM_DESTROY:
                    Window->NativeHandle = nullptr;
                    return 0;
                default:
                    break;
            }
        }
        return DefWindowProcW(Handle, Message, WParam, LParam);
    }
};

namespace
{
constexpr const wchar_t* WindowClassName = L"PetriWindow";
constexpr DWORD WindowStyle = WS_OVERLAPPEDWINDOW;

bool RegisterWindowClass(WNDPROC Procedure)
{
    // Must precede the first window, or sizes are scaled instead of physical pixels.
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
    {
        PE_LOG(LogCore, Warning, "Failed to set DPI awareness (error {})", GetLastError());
    }

    WNDCLASSEXW WindowClass = {};
    WindowClass.cbSize = sizeof(WindowClass);
    WindowClass.lpfnWndProc = Procedure;
    WindowClass.hInstance = GetModuleHandleW(nullptr);
    WindowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    WindowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    WindowClass.lpszClassName = WindowClassName;
    return RegisterClassExW(&WindowClass) != 0;
}
}

PWindow::PWindow(const PWindowDesc& Desc)
{
    static const bool bRegistered = RegisterWindowClass(&PMessageHandler::Handle);
    if (!bRegistered)
    {
        PE_LOG(LogCore, Fatal, "Failed to register the window class (error {})", GetLastError());
    }

    const PWideString Title(Desc.Title);
    const HWND Handle = CreateWindowExW(
        0,
        WindowClassName,
        Title.CStr(),
        WindowStyle,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        nullptr,
        nullptr,
        GetModuleHandleW(nullptr),
        this);
    if (!Handle)
    {
        PE_LOG(LogCore, Fatal, "Failed to create a window (error {})", GetLastError());
    }
    NativeHandle = Handle;
    DpiScale = ToDpiScale(GetDpiForWindow(Handle));

    // The border size depends on the monitor, which is known only after creation.
    RECT Rect = {0, 0, Desc.Width, Desc.Height};
    AdjustWindowRectExForDpi(&Rect, WindowStyle, FALSE, 0, GetDpiForWindow(Handle));
    SetWindowPos(
        Handle,
        nullptr,
        0,
        0,
        Rect.right - Rect.left,
        Rect.bottom - Rect.top,
        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(Handle, SW_SHOW);

    PE_LOG(LogCore, Info, "Window created: {}x{}", Width, Height);
}

PWindow::~PWindow()
{
    if (NativeHandle)
    {
        DestroyWindow(static_cast<HWND>(NativeHandle));
    }
}

void PWindow::PumpMessages()
{
    MSG Message = {};
    while (PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

void PWindow::WaitForMessage()
{
    WaitMessage();
}

bool PWindow::IsOpen() const
{
    return NativeHandle != nullptr;
}

bool PWindow::IsMinimized() const
{
    return bMinimized;
}

int32 PWindow::GetWidth() const
{
    return Width;
}

int32 PWindow::GetHeight() const
{
    return Height;
}

float PWindow::GetDpiScale() const
{
    return DpiScale;
}

void* PWindow::GetNativeHandle() const
{
    return NativeHandle;
}

void PWindow::SetMessageHook(PWindowMessageHook Hook, void* UserData)
{
    MessageHook = Hook;
    MessageHookUserData = UserData;
}
