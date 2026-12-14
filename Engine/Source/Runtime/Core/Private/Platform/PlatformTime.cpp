#include "Core/Platform/PlatformTime.h"

#include "Core/CoreTypes.h"

#include <Windows.h>

namespace
{
int64 ToTicks(const FILETIME& Time)
{
    return static_cast<int64>(Time.dwHighDateTime) << 32 | static_cast<int64>(Time.dwLowDateTime);
}
}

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

double PPlatformTime::GetSecondsSinceProcessStart()
{
    constexpr double TicksPerSecond = 1e7;
    FILETIME Start = {};
    FILETIME Exit = {};
    FILETIME Kernel = {};
    FILETIME User = {};
    GetProcessTimes(GetCurrentProcess(), &Start, &Exit, &Kernel, &User);
    FILETIME Now = {};
    GetSystemTimePreciseAsFileTime(&Now);
    return static_cast<double>(ToTicks(Now) - ToTicks(Start)) / TicksPerSecond;
}
