#include "Core/Assert.h"

#include "Core/Containers/String.h"
#include "Core/Platform/PlatformDebug.h"

void PAssert::Fail(const char* Expression, const char* File, int Line)
{
    PPlatformDebug::Output(PString::Format("Assertion failed: {} ({}:{})\n", Expression, File, Line));
}
