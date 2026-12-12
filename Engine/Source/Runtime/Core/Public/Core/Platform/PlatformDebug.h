#pragma once

#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"

class PPlatformDebug
{
public:
    static void Output(PStringView Text);
    static bool IsDebuggerAttached();

    // Ends the process at once, without running destructors or notifying DLLs.
    [[noreturn]] static void Terminate(int32 ExitCode);
};
