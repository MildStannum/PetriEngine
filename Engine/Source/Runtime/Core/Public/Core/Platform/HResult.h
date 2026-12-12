#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"

class PHResult
{
public:
    // Result is an HRESULT. Failure is fatal.
    static void Check(long Result, const char* Expression, const char* File, int32 Line);

    // The code and the message of the system.
    static PString ToString(long Result);
};

#define PE_CHECK_HR(Expression) PHResult::Check((Expression), #Expression, __FILE__, __LINE__)
