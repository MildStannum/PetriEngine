#pragma once

#include "Core/CoreTypes.h"

class PHResult
{
public:
    // Result is an HRESULT. Failure is fatal.
    static void Check(long Result, const char* Expression, const char* File, int32 Line);
};

#define PE_CHECK_HR(Expression) PHResult::Check((Expression), #Expression, __FILE__, __LINE__)
