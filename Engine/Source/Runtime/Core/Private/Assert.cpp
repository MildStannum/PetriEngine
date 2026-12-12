#include "Core/Assert.h"

#include "Core/Log.h"

void PAssert::Fail(const char* Expression, const char* File, int Line)
{
    PE_LOG(LogCore, Error, "Assertion failed: {} ({}:{})", Expression, File, Line);
}
