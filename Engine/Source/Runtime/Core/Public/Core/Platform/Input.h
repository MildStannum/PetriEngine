#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Vector.h"

// Does not tell left and right modifier keys apart.
enum class PKey : uint8
{
    Unknown,
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    Num0,
    Num1,
    Num2,
    Num3,
    Num4,
    Num5,
    Num6,
    Num7,
    Num8,
    Num9,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    Left,
    Right,
    Up,
    Down,
    Space,
    Enter,
    Escape,
    Tab,
    Backspace,
    Delete,
    Shift,
    Control,
    Alt,
    Count,
};

enum class PMouseButton : uint8
{
    Left,
    Right,
    Middle,
    Count,
};

// The keyboard and mouse state of a window, for the current frame. PWindow fills it.
class PInput
{
public:
    bool IsKeyDown(PKey Key) const;

    // True only in the frame the key went down. Repeats of a held key do not count.
    bool WasKeyPressed(PKey Key) const;
    bool WasKeyReleased(PKey Key) const;

    bool IsMouseButtonDown(PMouseButton Button) const;
    bool WasMouseButtonPressed(PMouseButton Button) const;
    bool WasMouseButtonReleased(PMouseButton Button) const;

    // In pixels of the client area.
    PVector2 GetMousePosition() const;

    // The raw movement of the mouse in this frame, in counts of the device. X is right, Y is down.
    // Not affected by the cursor being captured or by pointer acceleration.
    PVector2 GetMouseDelta() const;

    // In notches in this frame. Positive is away from the user.
    float GetWheelDelta() const;

private:
    friend class PWindow;

    struct PButtonState
    {
        bool bDown = false;
        bool bPressed = false;
        bool bReleased = false;

        void Set(bool bInDown);
    };

    const PButtonState& GetState(PKey Key) const;
    const PButtonState& GetState(PMouseButton Button) const;
    void SetKeyDown(PKey Key, bool bDown);
    void SetMouseButtonDown(PMouseButton Button, bool bDown);
    bool IsAnyMouseButtonDown() const;

    // Forgets what happened in the last frame.
    void BeginFrame();
    void ReleaseAll();

    PButtonState Keys[static_cast<int32>(PKey::Count)];
    PButtonState MouseButtons[static_cast<int32>(PMouseButton::Count)];
    PVector2 MousePosition;
    PVector2 MouseDelta;
    float WheelDelta = 0.0f;
};
