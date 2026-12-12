#include "RenderCore/ShaderLibrary.h"

#include "Core/Assert.h"
#include "Core/Misc/Hash.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/PlatformTime.h"
#include "RenderCore/RenderCoreLog.h"
#include "ShaderCache.h"

#include <utility>

namespace
{
uint64 HashString(const PString& Text)
{
    return PHash::HashBytes(Text.CStr(), static_cast<uint64>(Text.Length()));
}

// The names on the disk may differ in case from the names in the source.
bool ContainsAny(const PArray<PShaderDependency>& Dependencies, const PArray<PString>& VirtualPaths)
{
    for (const PShaderDependency& Dependency : Dependencies)
    {
        for (const PString& VirtualPath : VirtualPaths)
        {
            if (PStringView(Dependency.VirtualPath).EqualsIgnoreCase(VirtualPath))
            {
                return true;
            }
        }
    }
    return false;
}
}

uint64 PShaderDesc::GetHash() const
{
    uint64 Hash = HashString(VirtualPath);
    Hash = PHash::Combine(Hash, HashString(EntryPoint));
    Hash = PHash::Combine(Hash, static_cast<uint64>(Stage));
    for (const PShaderDefine& Define : Defines)
    {
        Hash = PHash::Combine(Hash, HashString(Define.Name));
        Hash = PHash::Combine(Hash, HashString(Define.Value));
    }
    return Hash;
}

PShader::PShader(const PShaderDesc& InDesc) : Desc(InDesc)
{
}

const PShaderDesc& PShader::GetDesc() const
{
    return Desc;
}

bool PShader::HasBytecode() const
{
    return !Bytecode.IsEmpty();
}

PShaderBytecode PShader::GetBytecode() const
{
    PE_ASSERT(HasBytecode());
    return {Bytecode.GetData(), static_cast<uint64>(Bytecode.Num())};
}

uint32 PShader::GetVersion() const
{
    return Version;
}

const PString& PShader::GetError() const
{
    return Error;
}

const PArray<PShaderDependency>& PShader::GetDependencies() const
{
    return Dependencies;
}

PShaderLibrary::PShaderLibrary(const PShaderCompiler& InCompiler)
    : Compiler(InCompiler),
      Cache(PUniquePtr<PShaderCache>::Make(PPaths::GetShaderCacheDir()))
{
}

PShaderLibrary::~PShaderLibrary() = default;

PShaderHandle PShaderLibrary::Load(const PShaderDesc& Desc)
{
    if (const PShaderHandle* Found = HandlesByDesc.Find(Desc))
    {
        return *Found;
    }

    const PShaderHandle Handle = {static_cast<uint32>(Shaders.Num()), 0};
    Compile(*Shaders.Emplace(PUniquePtr<PShader>::Make(Desc)));
    Handles.Add(Handle);
    HandlesByDesc.Add(Desc, Handle);
    return Handle;
}

const PShader& PShaderLibrary::GetShader(PShaderHandle Handle) const
{
    PE_ASSERT(Handle.Index < static_cast<uint32>(Shaders.Num()));
    return *Shaders[static_cast<int32>(Handle.Index)];
}

void PShaderLibrary::RecompileAll()
{
    PArray<PShader*> Targets;
    for (const PUniquePtr<PShader>& Shader : Shaders)
    {
        Targets.Add(Shader.Get());
    }
    Recompile(Targets, "");
}

void PShaderLibrary::RecompileChanged(const PArray<PString>& VirtualPaths)
{
    PArray<PShader*> Targets;
    for (const PUniquePtr<PShader>& Shader : Shaders)
    {
        if (!Shader->Error.IsEmpty() || ContainsAny(Shader->Dependencies, VirtualPaths))
        {
            Targets.Add(Shader.Get());
        }
    }
    if (!Targets.IsEmpty())
    {
        Recompile(Targets, PString::Format(" for {} changed file(s)", VirtualPaths.Num()));
    }
}

int32 PShaderLibrary::GetShaderCount() const
{
    return Shaders.Num();
}

int32 PShaderLibrary::GetErrorCount() const
{
    int32 Count = 0;
    for (const PUniquePtr<PShader>& Shader : Shaders)
    {
        Count += Shader->Error.IsEmpty() ? 0 : 1;
    }
    return Count;
}

int32 PShaderLibrary::GetCompileCount() const
{
    return CompileCount;
}

int32 PShaderLibrary::GetCacheHitCount() const
{
    return CacheHitCount;
}

const PArray<PShaderHandle>& PShaderLibrary::GetShaders() const
{
    return Handles;
}

void PShaderLibrary::Recompile(const PArray<PShader*>& Targets, PStringView Reason)
{
    const double StartSeconds = PPlatformTime::GetSeconds();
    const int32 OldCacheHitCount = CacheHitCount;
    int32 ChangedCount = 0;
    int32 FailedCount = 0;
    for (PShader* Shader : Targets)
    {
        if (Compile(*Shader))
        {
            ++ChangedCount;
            PE_LOG(LogShader, Info, "Changed {} ({})", Shader->Desc.VirtualPath, Shader->Desc.EntryPoint);
        }
        FailedCount += Shader->Error.IsEmpty() ? 0 : 1;
    }
    PE_LOG(
        LogShader,
        Info,
        "Recompiled {} shaders{} in {:.1f} ms: {} from the cache, {} changed, {} failed",
        Targets.Num(),
        Reason,
        (PPlatformTime::GetSeconds() - StartSeconds) * 1000.0,
        CacheHitCount - OldCacheHitCount,
        ChangedCount,
        FailedCount);
}

bool PShaderLibrary::Compile(PShader& Shader)
{
    PResult<PCompiledShader> Result = FindOrCompile(Shader.Desc);
    if (!Result.IsOk())
    {
        Shader.Error = Result.GetError();
        return false;
    }

    PCompiledShader& Compiled = Result.GetValue();
    Shader.Error.Clear();
    Shader.Dependencies = std::move(Compiled.Dependencies);
    if (Shader.Bytecode == Compiled.Bytecode)
    {
        return false;
    }
    Shader.Bytecode = std::move(Compiled.Bytecode);
    ++Shader.Version;
    return true;
}

PResult<PCompiledShader> PShaderLibrary::FindOrCompile(const PShaderDesc& Desc)
{
    PShaderCompileDesc CompileDesc;
    CompileDesc.VirtualPath = Desc.VirtualPath;
    CompileDesc.EntryPoint = Desc.EntryPoint;
    CompileDesc.Stage = Desc.Stage;
    CompileDesc.Defines = Desc.Defines;

    const PString CacheKey = Compiler.GetCacheKey(CompileDesc);
    PResult<PCachedShader> Found = Cache->Find(CacheKey);
    if (Found.IsOk())
    {
        ++CacheHitCount;
        PCachedShader& Cached = Found.GetValue();
        if (!Cached.Warnings.IsEmpty())
        {
            PE_LOG(
                LogShader,
                Warning,
                "Read {} ({}) from the cache, with warnings:\n{}",
                Desc.VirtualPath,
                Desc.EntryPoint,
                Cached.Warnings);
        }
        return PCompiledShader{std::move(Cached.Bytecode), std::move(Cached.Dependencies), std::move(Cached.Warnings)};
    }

    ++CompileCount;
    PResult<PCompiledShader> Compiled = Compiler.Compile(CompileDesc);
    if (Compiled.IsOk())
    {
        Cache->Store(CacheKey, Compiled.GetValue());
    }
    return Compiled;
}
