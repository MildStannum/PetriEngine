#include "Core/Platform/HResult.h"

#include "Core/Log.h"
#include "Platform/SystemMessage.h"

#include <Windows.h>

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
        PSystemMessage::Get(static_cast<uint32>(Result)),
        File,
        Line);
}
