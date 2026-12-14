#include "Core/Platform/Window.h"

#include "Core/Containers/WideString.h"
#include "Core/Log.h"

#include <Windows.h>

#include <hidusage.h>
#include <shellapi.h>

#include <utility>

namespace
{
float ToDpiScale(uint32 Dpi)
{
    return static_cast<float>(Dpi) / USER_DEFAULT_SCREEN_DPI;
}

PKey OffsetKey(PKey First, WPARAM Offset)
{
    return static_cast<PKey>(static_cast<WPARAM>(First) + Offset);
}

PKey ToKey(WPARAM VirtualKey)
{
    if (VirtualKey >= 'A' && VirtualKey <= 'Z')
    {
        return OffsetKey(PKey::A, VirtualKey - 'A');
    }
    if (VirtualKey >= '0' && VirtualKey <= '9')
    {
        return OffsetKey(PKey::Num0, VirtualKey - '0');
    }
    if (VirtualKey >= VK_F1 && VirtualKey <= VK_F12)
    {
        return OffsetKey(PKey::F1, VirtualKey - VK_F1);
    }
    switch (VirtualKey)
    {
        case VK_LEFT:
            return PKey::Left;
        case VK_RIGHT:
            return PKey::Right;
        case VK_UP:
            return PKey::Up;
        case VK_DOWN:
            return PKey::Down;
        case VK_SPACE:
            return PKey::Space;
        case VK_RETURN:
            return PKey::Enter;
        case VK_ESCAPE:
            return PKey::Escape;
        case VK_TAB:
            return PKey::Tab;
        case VK_BACK:
            return PKey::Backspace;
        case VK_DELETE:
            return PKey::Delete;
        case VK_SHIFT:
            return PKey::Shift;
        case VK_CONTROL:
            return PKey::Control;
        case VK_MENU:
            return PKey::Alt;
        default:
            return PKey::Unknown;
    }
}

// WParam and LParam are those of a key message.
PKey GetMessageKey(WPARAM WParam, LPARAM LParam)
{
    if (WParam != VK_PROCESSKEY)
    {
        return ToKey(WParam);
    }

    // The IME hides the key while it composes, for example in Hangul mode. Only letters, because the scan codes of
    // other keys depend on more than the code.
    const PKey Key = ToKey(MapVirtualKeyW(LOBYTE(HIWORD(LParam)), MAPVK_VSC_TO_VK));
    return Key >= PKey::A && Key <= PKey::Z ? Key : PKey::Unknown;
}
}

class PWindow::PMessageHandler
{
public:
    static void UpdateInput(PWindow& Window, HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam)
    {
        PInput& Input = Window.Input;
        switch (Message)
        {
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
                Input.SetKeyDown(GetMessageKey(WParam, LParam), true);
                break;
            case WM_KEYUP:
            case WM_SYSKEYUP:
                Input.SetKeyDown(GetMessageKey(WParam, LParam), false);
                break;
            case WM_LBUTTONDOWN:
                SetMouseButtonDown(Input, Handle, PMouseButton::Left, true);
                break;
            case WM_LBUTTONUP:
                SetMouseButtonDown(Input, Handle, PMouseButton::Left, false);
                break;
            case WM_RBUTTONDOWN:
                SetMouseButtonDown(Input, Handle, PMouseButton::Right, true);
                break;
            case WM_RBUTTONUP:
                SetMouseButtonDown(Input, Handle, PMouseButton::Right, false);
                break;
            case WM_MBUTTONDOWN:
                SetMouseButtonDown(Input, Handle, PMouseButton::Middle, true);
                break;
            case WM_MBUTTONUP:
                SetMouseButtonDown(Input, Handle, PMouseButton::Middle, false);
                break;
            case WM_MOUSEMOVE:
                // Negative to the left of and above the client area.
                Input.MousePosition = {
                    static_cast<float>(static_cast<int16>(LOWORD(LParam))),
                    static_cast<float>(static_cast<int16>(HIWORD(LParam)))};
                break;
            case WM_MOUSEWHEEL:
                Input.WheelDelta += static_cast<float>(GET_WHEEL_DELTA_WPARAM(WParam)) / WHEEL_DELTA;
                break;
            case WM_INPUT:
                AddMouseDelta(Input, reinterpret_cast<HRAWINPUT>(LParam));
                break;
            case WM_KILLFOCUS:
                // The messages that release them go to another window.
                Input.ReleaseAll();
                Window.SetMouseCaptured(false);
                break;
            default:
                break;
        }
    }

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
            const bool bHandled = Window->MessageHook &&
                                  Window->MessageHook(Window->MessageHookUserData, Handle, Message, WParam, LParam);
            UpdateInput(*Window, Handle, Message, WParam, LParam);
            if (bHandled)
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
                case WM_DROPFILES:
                    Window->FileDrops.Add(ReadFileDrop(reinterpret_cast<HDROP>(WParam)));
                    return 0;
                case WM_CLOSE:
                    Window->bCloseRequested = true;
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

private:
    static void SetMouseButtonDown(PInput& Input, HWND Handle, PMouseButton Button, bool bDown)
    {
        Input.SetMouseButtonDown(Button, bDown);

        // Otherwise a release outside the window goes to another window.
        if (bDown)
        {
            SetCapture(Handle);
        }
        else if (!Input.IsAnyMouseButtonDown() && GetCapture() == Handle)
        {
            ReleaseCapture();
        }
    }

    static PFileDrop ReadFileDrop(HDROP Handle)
    {
        constexpr UINT CountQuery = 0xFFFFFFFF;
        PFileDrop Drop;
        const UINT Count = DragQueryFileW(Handle, CountQuery, nullptr, 0);
        for (UINT Index = 0; Index < Count; ++Index)
        {
            // Without the null terminator.
            const UINT Length = DragQueryFileW(Handle, Index, nullptr, 0);
            PArray<wchar_t> Text;
            Text.SetNum(static_cast<int32>(Length) + 1);
            DragQueryFileW(Handle, Index, Text.GetData(), Length + 1);
            Drop.Paths.Add(PPath(PWideString::ToUtf8(Text.GetData())));
        }
        POINT Position = {};
        DragQueryPoint(Handle, &Position);
        Drop.Position = {static_cast<float>(Position.x), static_cast<float>(Position.y)};
        DragFinish(Handle);
        return Drop;
    }

    static void AddMouseDelta(PInput& Input, HRAWINPUT Handle)
    {
        RAWINPUT Data = {};
        UINT Size = sizeof(Data);
        if (GetRawInputData(Handle, RID_INPUT, &Data, &Size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1))
        {
            return;
        }
        if (Data.header.dwType == RIM_TYPEMOUSE && !(Data.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
        {
            Input.MouseDelta.X += static_cast<float>(Data.data.mouse.lLastX);
            Input.MouseDelta.Y += static_cast<float>(Data.data.mouse.lLastY);
        }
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

PWindow::PWindow(const PWindowDesc& Desc) : Title(Desc.Title)
{
    static const bool bRegistered = RegisterWindowClass(&PMessageHandler::Handle);
    if (!bRegistered)
    {
        PE_LOG(LogCore, Fatal, "Failed to register the window class (error {})", GetLastError());
    }

    const PWideString WideTitle(Title);
    const HWND Handle = CreateWindowExW(
        Desc.bOffScreen ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0,
        WindowClassName,
        WideTitle.CStr(),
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
    constexpr int OffScreenMargin = 100;
    SetWindowPos(
        Handle,
        nullptr,
        GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + OffScreenMargin,
        GetSystemMetrics(SM_YVIRTUALSCREEN),
        Rect.right - Rect.left,
        Rect.bottom - Rect.top,
        SWP_NOZORDER | SWP_NOACTIVATE | (Desc.bOffScreen ? 0 : SWP_NOMOVE));

    // Keeps the normal mouse messages.
    RAWINPUTDEVICE Mouse = {};
    Mouse.usUsagePage = HID_USAGE_PAGE_GENERIC;
    Mouse.usUsage = HID_USAGE_GENERIC_MOUSE;
    Mouse.hwndTarget = Handle;
    if (!RegisterRawInputDevices(&Mouse, 1, sizeof(Mouse)))
    {
        PE_LOG(LogCore, Warning, "Failed to register raw mouse input (error {})", GetLastError());
    }
    ShowWindow(Handle, Desc.bOffScreen ? SW_SHOWNOACTIVATE : SW_SHOW);

    PE_LOG(LogCore, Info, "Window created: {}x{}", Width, Height);
}

PWindow::~PWindow()
{
    Close();
}

void PWindow::PumpMessages()
{
    Input.BeginFrame();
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

void PWindow::Restore()
{
    ShowWindow(static_cast<HWND>(NativeHandle), SW_RESTORE);
}

bool PWindow::ConsumeCloseRequest()
{
    return std::exchange(bCloseRequested, false);
}

void PWindow::Close()
{
    if (NativeHandle)
    {
        DestroyWindow(static_cast<HWND>(NativeHandle));
    }
}

void PWindow::SetFileDropEnabled(bool bEnabled)
{
    DragAcceptFiles(static_cast<HWND>(NativeHandle), bEnabled);
}

PArray<PFileDrop> PWindow::ConsumeFileDrops()
{
    return std::exchange(FileDrops, {});
}

const PString& PWindow::GetTitle() const
{
    return Title;
}

void PWindow::SetTitle(PStringView InTitle)
{
    Title = PString(InTitle);
    SetWindowTextW(static_cast<HWND>(NativeHandle), PWideString(Title).CStr());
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

const PInput& PWindow::GetInput() const
{
    return Input;
}

void PWindow::SetMouseCaptured(bool bCaptured)
{
    if (bMouseCaptured == bCaptured)
    {
        return;
    }
    bMouseCaptured = bCaptured;

    // The count of ShowCursor() hides the cursor whatever shape the message hook sets.
    ShowCursor(!bCaptured);
    POINT Position = {};
    if (bCaptured && GetCursorPos(&Position))
    {
        const RECT Pixel = {Position.x, Position.y, Position.x + 1, Position.y + 1};
        ClipCursor(&Pixel);
    }
    else
    {
        ClipCursor(nullptr);
    }
}

bool PWindow::IsMouseCaptured() const
{
    return bMouseCaptured;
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
