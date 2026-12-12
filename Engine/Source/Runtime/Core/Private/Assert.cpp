#include "Core/Assert.h"

#include "Core/Platform/PlatformDebug.h"

#include <format>
#include <string>

void PAssert::Fail(const char* Expression, const char* File, int Line)
{
    const std::string Message = std::format("Assertion failed: {} ({}:{})\n", Expression, File, Line);
    PPlatformDebug::Output(Message.c_str());
}
