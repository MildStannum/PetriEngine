#pragma once

#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"

class PPlatformThread
{
public:
    // Shown by debuggers.
    static void SetCurrentThreadName(PStringView Name);

    static int32 GetLogicalCoreCount();
};
