#include "Core/Platform/PlatformThread.h"

#include "Core/Containers/WideString.h"

#include <Windows.h>

void PPlatformThread::SetCurrentThreadName(PStringView Name)
{
    SetThreadDescription(GetCurrentThread(), PWideString(Name).CStr());
}

int32 PPlatformThread::GetLogicalCoreCount()
{
    return static_cast<int32>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
}
