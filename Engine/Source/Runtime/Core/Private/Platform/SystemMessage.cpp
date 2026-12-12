#include "Platform/SystemMessage.h"

#include "Core/Containers/WideString.h"

#include <Windows.h>

PString PSystemMessage::Get(uint32 Code)
{
    wchar_t Buffer[512];
    DWORD Length = FormatMessageW(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        Code,
        0,
        Buffer,
        ARRAYSIZE(Buffer),
        nullptr);

    // System messages end with a line break.
    while (Length > 0 && (Buffer[Length - 1] == L'\r' || Buffer[Length - 1] == L'\n' || Buffer[Length - 1] == L' '))
    {
        --Length;
    }
    return PWideString::ToUtf8(Buffer, static_cast<int32>(Length));
}
