#include "Core/Platform/HResult.h"

#include "Core/Containers/WideString.h"
#include "Core/Log.h"

#include <Windows.h>

namespace
{
PString GetSystemMessage(HRESULT Result)
{
    wchar_t Buffer[512];
    DWORD Length = FormatMessageW(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        static_cast<DWORD>(Result),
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
}

void PHResult::Check(long Result, const char* Expression, const char* File, int32 Line)
{
    if (SUCCEEDED(Result))
    {
        return;
    }
    PE_LOG(
        LogCore,
        Fatal,
        "{} failed: 0x{:08X} {} ({}:{})",
        Expression,
        static_cast<uint32>(Result),
        GetSystemMessage(Result),
        File,
        Line);
}
