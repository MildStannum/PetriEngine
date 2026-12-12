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
    PE_LOG(LogCore, Fatal, "{} failed: {} ({}:{})", Expression, ToString(Result), File, Line);
}

PString PHResult::ToString(long Result)
{
    const uint32 Code = static_cast<uint32>(Result);
    return PString::Format("0x{:08X} {}", Code, PSystemMessage::Get(Code));
}
