#pragma once

#include "Core/Misc/Path.h"
#include "Core/Result.h"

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

    // Source files of assets and their .pmeta files. The directories may not exist.
    static PPath GetEngineContentDir();
    static PPath GetProjectContentDir();

    static PPath GetSavedDir();
    static PPath GetLogDir();
    static PPath GetCaptureDir();
    static PPath GetShaderCacheDir();
    static PPath GetAssetCacheDir();
    static PPath GetSettingsFile();
    static PString GetProjectName();

    // "/Engine/..." is in the Engine directory of the engine, and "/Project/..." in the project directory.
    static PResult<PPath> ToRealPath(PStringView VirtualPath);

    // The reverse of ToRealPath(). Fails if the path is in neither directory.
    static PResult<PString> ToVirtualPath(const PPath& RealPath);
};
