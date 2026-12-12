#include "Core/Misc/Paths.h"

#include "Core/Assert.h"

namespace
{
PPath ProjectDir;
}

void PPaths::SetProjectDir(const PPath& Path)
{
    ProjectDir = Path;
}

const PPath& PPaths::GetEngineDir()
{
    static const PPath EngineDir = PE_ENGINE_DIR;
    return EngineDir;
}

const PPath& PPaths::GetProjectDir()
{
    PE_ASSERT(!ProjectDir.IsEmpty());
    return ProjectDir;
}

PPath PPaths::GetEngineShaderDir()
{
    return GetEngineDir() / "Engine/Shaders";
}

PPath PPaths::GetProjectShaderDir()
{
    return GetProjectDir() / "Shaders";
}

PPath PPaths::GetSavedDir()
{
    return GetProjectDir() / "Saved";
}

PPath PPaths::GetLogDir()
{
    return GetSavedDir() / "Logs";
}

PString PPaths::GetProjectName()
{
    return GetProjectDir().GetFileName();
}
