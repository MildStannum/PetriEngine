#include "RenderCore/ShaderLibrary.h"

#include "Core/Assert.h"
#include "Core/Async/JobQueue.h"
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

PString PShaderDesc::GetDefineText() const
{
    return PShaderDefine::GetText(Defines);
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

const PShaderReflection& PShader::GetReflection() const
{
    return Reflection;
}

uint32 PShader::GetVersion() const
{
    return Version;
}

PShaderBytecode PShader::GetNextBytecode() const
{
    if (!HasPendingBytecode())
    {
        return GetBytecode();
    }
    return {PendingBytecode.GetData(), static_cast<uint64>(PendingBytecode.Num())};
}

uint32 PShader::GetNextVersion() const
{
    return HasPendingBytecode() ? PendingVersion : Version;
}

const PString& PShader::GetError() const
{
    return Error;
}

const PArray<PShaderDependency>& PShader::GetDependencies() const
{
    return Dependencies;
}

bool PShader::IsUsed() const
{
    return UserCount > 0;
}

bool PShader::IsCompiling() const
{
    return bCompiling;
}

bool PShader::HasPendingBytecode() const
{
    return !PendingBytecode.IsEmpty();
}

PShaderLibrary::PShaderLibrary(const PShaderCompiler& InCompiler, PJobQueue& InJobQueue)
    : Compiler(InCompiler),
      JobQueue(InJobQueue),
      Cache(PUniquePtr<PShaderCache>::Make(PPaths::GetShaderCacheDir()))
{
}

PShaderLibrary::~PShaderLibrary()
{
    // Each compiling shader has one job.
    std::unique_lock Lock(ResultMutex);
    while (Results.Num() < CompilingCount)
    {
        ResultAdded.wait(Lock);
    }
}

PShaderHandle PShaderLibrary::Load(const PShaderDesc& Desc)
{
    if (const PShaderHandle* Found = HandlesByDesc.Find(Desc))
    {
        PShader& Shader = *Shaders[static_cast<int32>(Found->Index)];
        ++Shader.UserCount;
        // The files may have changed while nothing used it.
        if (Shader.UserCount == 1)
        {
            RequestCompile(*Found);
        }
        return *Found;
    }

    const PShaderHandle Handle = {static_cast<uint32>(Shaders.Num()), 0};
    Shaders.Add(PUniquePtr<PShader>::Make(Desc));
    Shaders.Last()->UserCount = 1;
    Handles.Add(Handle);
    HandlesByDesc.Add(Desc, Handle);
    RequestCompile(Handle);
    return Handle;
}

void PShaderLibrary::Release(PShaderHandle Handle)
{
    PE_ASSERT(GetShader(Handle).IsUsed());
    --Shaders[static_cast<int32>(Handle.Index)]->UserCount;
}

const PShader& PShaderLibrary::GetShader(PShaderHandle Handle) const
{
    PE_ASSERT(Handle.Index < static_cast<uint32>(Shaders.Num()));
    return *Shaders[static_cast<int32>(Handle.Index)];
}

void PShaderLibrary::RecompileAll()
{
    for (const PShaderHandle Handle : Handles)
    {
        if (GetShader(Handle).IsUsed())
        {
            RequestCompile(Handle);
        }
    }
}

void PShaderLibrary::RecompileChanged(const PArray<PString>& VirtualPaths)
{
    for (const PShaderHandle Handle : Handles)
    {
        const PShader& Shader = GetShader(Handle);
        if (!Shader.IsUsed())
        {
            continue;
        }
        // The files of a running compile are not known yet.
        if (Shader.bCompiling || !Shader.Error.IsEmpty() || ContainsAny(Shader.Dependencies, VirtualPaths))
        {
            RequestCompile(Handle);
        }
    }
}

void PShaderLibrary::Tick()
{
    ProcessResults(TakeResults(false));
    ApplyIfReady();
}

void PShaderLibrary::Flush()
{
    while (CompilingCount > 0)
    {
        ProcessResults(TakeResults(true));
    }
    Apply();
}

void PShaderLibrary::SetAutoApply(bool bInAutoApply)
{
    bAutoApply = bInAutoApply;
}

void PShaderLibrary::SetApplyCondition(PFunction<bool()> InApplyCondition)
{
    ApplyCondition = std::move(InApplyCondition);
}

bool PShaderLibrary::IsAutoApply() const
{
    return bAutoApply;
}

void PShaderLibrary::ApplyPending()
{
    bApplyRequested = true;
}

int32 PShaderLibrary::GetCompilingCount() const
{
    return CompilingCount;
}

int32 PShaderLibrary::GetPendingCount() const
{
    int32 Count = 0;
    for (const PUniquePtr<PShader>& Shader : Shaders)
    {
        Count += Shader->HasPendingBytecode() ? 1 : 0;
    }
    return Count;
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
        Count += Shader->IsUsed() && !Shader->Error.IsEmpty() ? 1 : 0;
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

void PShaderLibrary::RequestCompile(PShaderHandle Handle)
{
    PShader& Shader = *Shaders[static_cast<int32>(Handle.Index)];
    if (Shader.bCompiling)
    {
        Shader.bCompileAgain = true;
        return;
    }

    if (CompilingCount == 0)
    {
        Batch = {};
        Batch.StartSeconds = PPlatformTime::GetSeconds();
    }
    ++CompilingCount;
    Shader.bCompiling = true;
    AddJob(Handle);
}

void PShaderLibrary::AddJob(PShaderHandle Handle)
{
    const PShaderDesc& Desc = GetShader(Handle).Desc;
    PShaderCompileDesc CompileDesc;
    CompileDesc.VirtualPath = Desc.VirtualPath;
    CompileDesc.EntryPoint = Desc.EntryPoint;
    CompileDesc.Stage = Desc.Stage;
    CompileDesc.Defines = Desc.Defines;

    JobQueue.Add(
        [this, Handle, CompileDesc]()
        {
            PCompileResult Result = Compile(Handle, CompileDesc);
            // Notifies under the lock, because the library may be destroyed as soon as it sees the result.
            const std::scoped_lock Lock(ResultMutex);
            Results.Add(std::move(Result));
            ResultAdded.notify_one();
        });
}

PShaderLibrary::PCompileResult PShaderLibrary::Compile(PShaderHandle Handle, const PShaderCompileDesc& Desc) const
{
    const PString CacheKey = Compiler.GetCacheKey(Desc);
    PResult<PCachedShader> Found = Cache->Find(CacheKey);
    if (Found.IsOk())
    {
        PCachedShader& Cached = Found.GetValue();
        if (!Cached.Warnings.IsEmpty())
        {
            PE_LOG(
                LogShader,
                Warning,
                "Read {} ({}){} from the cache, with warnings:\n{}",
                Desc.VirtualPath,
                Desc.EntryPoint,
                PShaderDefine::GetText(Desc.Defines),
                Cached.Warnings);
        }
        PCompiledShader Shader{
            std::move(Cached.Bytecode),
            std::move(Cached.Dependencies),
            std::move(Cached.Warnings),
            std::move(Cached.Reflection)};
        return {Handle, std::move(Shader), true};
    }

    PResult<PCompiledShader> Shader = Compiler.Compile(Desc);
    if (Shader.IsOk())
    {
        Cache->Store(CacheKey, Shader.GetValue());
    }
    return {Handle, std::move(Shader), false};
}

PArray<PShaderLibrary::PCompileResult> PShaderLibrary::TakeResults(bool bWait)
{
    std::unique_lock Lock(ResultMutex);
    while (bWait && Results.IsEmpty())
    {
        ResultAdded.wait(Lock);
    }
    return std::exchange(Results, {});
}

void PShaderLibrary::ProcessResults(PArray<PCompileResult> NewResults)
{
    for (PCompileResult& Result : NewResults)
    {
        ++(Result.bFromCache ? CacheHitCount : CompileCount);
        ++(Result.bFromCache ? Batch.CacheHitCount : Batch.CompileCount);

        PShader& Shader = *Shaders[static_cast<int32>(Result.Handle.Index)];
        PE_ASSERT(Shader.bCompiling);
        if (Shader.bCompileAgain)
        {
            Shader.bCompileAgain = false;
            AddJob(Result.Handle);
            continue;
        }

        Shader.bCompiling = false;
        --CompilingCount;
        ProcessResult(Shader, std::move(Result.Shader));
    }

    if (CompilingCount == 0 && !NewResults.IsEmpty())
    {
        PE_LOG(
            LogShader,
            Info,
            "Finished {} shader compiles in {:.1f} ms: {} from the cache, {} changed, {} failed",
            Batch.CompileCount + Batch.CacheHitCount,
            (PPlatformTime::GetSeconds() - Batch.StartSeconds) * 1000.0,
            Batch.CacheHitCount,
            Batch.ChangedCount,
            Batch.FailedCount);
    }
}

void PShaderLibrary::ProcessResult(PShader& Shader, PResult<PCompiledShader> Result)
{
    Shader.PendingBytecode.Clear();
    if (!Result.IsOk())
    {
        Shader.Error = Result.GetError();
        ++Batch.FailedCount;
        return;
    }

    PCompiledShader& Compiled = Result.GetValue();
    Shader.Error.Clear();
    Shader.Dependencies = std::move(Compiled.Dependencies);
    // The defaults and the ranges of the parameters are not in the bytecode.
    if (Shader.Bytecode == Compiled.Bytecode && Shader.Reflection == Compiled.Reflection)
    {
        return;
    }

    ++Batch.ChangedCount;
    if (Shader.HasBytecode())
    {
        Shader.PendingBytecode = std::move(Compiled.Bytecode);
        Shader.PendingReflection = std::move(Compiled.Reflection);
        Shader.PendingVersion = ++Shader.LastVersion;
    }
    else
    {
        Shader.Bytecode = std::move(Compiled.Bytecode);
        Shader.Reflection = std::move(Compiled.Reflection);
        Shader.Version = ++Shader.LastVersion;
    }
}

void PShaderLibrary::ApplyIfReady()
{
    // A vertex shader must not be used with a pixel shader from before the same change.
    if (CompilingCount > 0)
    {
        return;
    }
    if (GetPendingCount() == 0)
    {
        bApplyRequested = false;
    }
    else if ((bAutoApply || bApplyRequested) && (!ApplyCondition || ApplyCondition()))
    {
        Apply();
    }
}

void PShaderLibrary::Apply()
{
    for (const PUniquePtr<PShader>& Shader : Shaders)
    {
        if (Shader->HasPendingBytecode())
        {
            Shader->Bytecode = std::exchange(Shader->PendingBytecode, {});
            Shader->Reflection = std::exchange(Shader->PendingReflection, {});
            Shader->Version = Shader->PendingVersion;
            const PShaderDesc& Desc = Shader->Desc;
            PE_LOG(LogShader, Info, "Applied {} ({}){}", Desc.VirtualPath, Desc.EntryPoint, Desc.GetDefineText());
        }
    }
    bApplyRequested = false;
}
