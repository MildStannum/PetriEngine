#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"

class PSystemMessage
{
public:
    // Code is a Win32 error or an HRESULT.
    static PString Get(uint32 Code);
};
