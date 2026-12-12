#pragma once

#include "Core/Misc/Path.h"

// Directories of the engine and the running project.
class PPaths
{
public:
    // Call it once at the start of main().
    static void SetProjectDir(const PPath& Path);

    static const PPath& GetEngineDir();
    static const PPath& GetProjectDir();
    static PPath GetEngineShaderDir();
    static PPath GetProjectShaderDir();
    static PPath GetSavedDir();
    static PPath GetLogDir();
    static PString GetProjectName();
};
