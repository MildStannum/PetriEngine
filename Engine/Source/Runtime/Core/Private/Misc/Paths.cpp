#include "Core/Misc/Paths.h"

#include "Core/Assert.h"

namespace
{
PPath ProjectDir;

constexpr const char* EnginePrefix = "/Engine/";
constexpr const char* ProjectPrefix = "/Project/";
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

PPath PPaths::GetEngineContentDir()
{
    return GetEngineDir() / "Engine/Content";
}

PPath PPaths::GetProjectContentDir()
{
    return GetProjectDir() / "Content";
}

PPath PPaths::GetSavedDir()
{
    return GetProjectDir() / "Saved";
}

PPath PPaths::GetLogDir()
{
    return GetSavedDir() / "Logs";
}

PPath PPaths::GetCaptureDir()
{
    return GetSavedDir() / "Captures";
}

PPath PPaths::GetShaderCacheDir()
{
    return GetSavedDir() / "ShaderCache";
}

PPath PPaths::GetAssetCacheDir()
{
    return GetSavedDir() / "Cache/Assets";
}

PPath PPaths::GetSettingsFile()
{
    return GetSavedDir() / "Settings.json";
}

PString PPaths::GetProjectName()
{
    return GetProjectDir().GetFileName();
}

PResult<PPath> PPaths::ToRealPath(PStringView VirtualPath)
{
    PPath Root;
    PStringView Rest;
    if (VirtualPath.StartsWith(EnginePrefix))
    {
        Root = GetEngineDir() / "Engine";
        Rest = VirtualPath.RightChop(PStringView(EnginePrefix).Length());
    }
    else if (VirtualPath.StartsWith(ProjectPrefix))
    {
        Root = GetProjectDir();
        Rest = VirtualPath.RightChop(PStringView(ProjectPrefix).Length());
    }
    else
    {
        return PError{PString::Format("Not a virtual path: {}", VirtualPath)};
    }

    const PPath Path = (Root / PPath(Rest)).GetNormalized();
    if (!(Path == Root) && !PStringView(Path.ToString()).StartsWith(Root.ToString() + "/"))
    {
        return PError{PString::Format("Virtual path leaves its root: {}", VirtualPath)};
    }
    return Path;
}

PResult<PString> PPaths::ToVirtualPath(const PPath& RealPath)
{
    const PString Path = RealPath.GetNormalized().ToString();
    const PString ProjectRoot = GetProjectDir().ToString() + "/";
    const PString EngineRoot = (GetEngineDir() / "Engine").ToString() + "/";
    if (PStringView(Path).StartsWith(ProjectRoot))
    {
        return ProjectPrefix + PString(PStringView(Path).RightChop(ProjectRoot.Length()));
    }
    if (PStringView(Path).StartsWith(EngineRoot))
    {
        return EnginePrefix + PString(PStringView(Path).RightChop(EngineRoot.Length()));
    }
    return PError{PString::Format("Not in the engine or the project: {}", RealPath)};
}
