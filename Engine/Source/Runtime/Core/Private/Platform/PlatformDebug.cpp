#include "Core/Platform/PlatformDebug.h"

#include <Windows.h>

#include <cstdio>
#include <string>

void PPlatformDebug::Output(const char* Text)
{
    const int BufferSize = MultiByteToWideChar(CP_UTF8, 0, Text, -1, nullptr, 0);
    std::wstring WideText(BufferSize, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, Text, -1, WideText.data(), BufferSize);

    OutputDebugStringW(WideText.c_str());

    // A console decodes bytes with its own code page, so it gets UTF-16. Files and pipes get UTF-8.
    const HANDLE ErrorHandle = GetStdHandle(STD_ERROR_HANDLE);
    DWORD ConsoleMode = 0;
    if (GetConsoleMode(ErrorHandle, &ConsoleMode))
    {
        WriteConsoleW(ErrorHandle, WideText.c_str(), static_cast<DWORD>(BufferSize - 1), nullptr, nullptr);
    }
    else
    {
        std::fputs(Text, stderr);
    }
}
