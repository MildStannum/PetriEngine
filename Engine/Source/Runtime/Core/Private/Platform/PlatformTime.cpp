#include "Core/Platform/PlatformTime.h"

#include "Core/CoreTypes.h"

#include <Windows.h>

double PPlatformTime::GetSeconds()
{
    static const int64 Frequency = []()
    {
        LARGE_INTEGER Value = {};
        QueryPerformanceFrequency(&Value);
        return Value.QuadPart;
    }();

    LARGE_INTEGER Counter = {};
    QueryPerformanceCounter(&Counter);
    return static_cast<double>(Counter.QuadPart) / static_cast<double>(Frequency);
}
