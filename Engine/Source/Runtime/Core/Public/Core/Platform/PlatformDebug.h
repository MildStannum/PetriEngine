#pragma once

#include "Core/Containers/StringView.h"

class PPlatformDebug
{
public:
    static void Output(PStringView Text);
    static bool IsDebuggerAttached();
};
