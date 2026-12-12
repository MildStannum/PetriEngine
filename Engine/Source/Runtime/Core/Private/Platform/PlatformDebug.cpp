#include "Core/Platform/PlatformDebug.h"

#include "Core/Containers/WideString.h"

#include <Windows.h>

#include <cstdio>

void PPlatformDebug::Output(PStringView Text)
{
    const PWideString WideText(Text);
    OutputDebugStringW(WideText.CStr());

    // A console decodes bytes with its own code page, so it gets UTF-16. Files and pipes get UTF-8.
    const HANDLE ErrorHandle = GetStdHandle(STD_ERROR_HANDLE);
    DWORD ConsoleMode = 0;
    if (GetConsoleMode(ErrorHandle, &ConsoleMode))
    {
        WriteConsoleW(ErrorHandle, WideText.CStr(), WideText.Length(), nullptr, nullptr);
    }
    else
    {
        std::fwrite(Text.GetData(), 1, Text.Length(), stderr);
    }
}

bool PPlatformDebug::IsDebuggerAttached()
{
    return IsDebuggerPresent() != FALSE;
}
