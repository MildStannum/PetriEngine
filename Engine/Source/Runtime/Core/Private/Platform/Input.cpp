#include "Core/Platform/Input.h"

#include "Core/Assert.h"

void PInput::PButtonState::Set(bool bInDown)
{
    bPressed |= bInDown && !bDown;
    bReleased |= !bInDown && bDown;
    bDown = bInDown;
}

bool PInput::IsKeyDown(PKey Key) const
{
    return GetState(Key).bDown;
}

bool PInput::WasKeyPressed(PKey Key) const
{
    return GetState(Key).bPressed;
}

bool PInput::WasKeyReleased(PKey Key) const
{
    return GetState(Key).bReleased;
}

bool PInput::IsMouseButtonDown(PMouseButton Button) const
{
    return GetState(Button).bDown;
}

bool PInput::WasMouseButtonPressed(PMouseButton Button) const
{
    return GetState(Button).bPressed;
}

bool PInput::WasMouseButtonReleased(PMouseButton Button) const
{
    return GetState(Button).bReleased;
}

PVector2 PInput::GetMousePosition() const
{
    return MousePosition;
}

PVector2 PInput::GetMouseDelta() const
{
    return MouseDelta;
}

float PInput::GetWheelDelta() const
{
    return WheelDelta;
}

const PInput::PButtonState& PInput::GetState(PKey Key) const
{
    PE_ASSERT(Key < PKey::Count);
    return Keys[static_cast<int32>(Key)];
}

const PInput::PButtonState& PInput::GetState(PMouseButton Button) const
{
    PE_ASSERT(Button < PMouseButton::Count);
    return MouseButtons[static_cast<int32>(Button)];
}

void PInput::SetKeyDown(PKey Key, bool bDown)
{
    if (Key != PKey::Unknown)
    {
        Keys[static_cast<int32>(Key)].Set(bDown);
    }
}

void PInput::SetMouseButtonDown(PMouseButton Button, bool bDown)
{
    MouseButtons[static_cast<int32>(Button)].Set(bDown);
}

bool PInput::IsAnyMouseButtonDown() const
{
    for (const PButtonState& Button : MouseButtons)
    {
        if (Button.bDown)
        {
            return true;
        }
    }
    return false;
}

void PInput::BeginFrame()
{
    for (PButtonState& Key : Keys)
    {
        Key.bPressed = false;
        Key.bReleased = false;
    }
    for (PButtonState& Button : MouseButtons)
    {
        Button.bPressed = false;
        Button.bReleased = false;
    }
    MouseDelta = PVector2::Zero;
    WheelDelta = 0.0f;
}

void PInput::ReleaseAll()
{
    for (PButtonState& Key : Keys)
    {
        Key.Set(false);
    }
    for (PButtonState& Button : MouseButtons)
    {
        Button.Set(false);
    }
}
