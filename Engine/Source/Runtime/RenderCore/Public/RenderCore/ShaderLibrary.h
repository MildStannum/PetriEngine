#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Templates/Function.h"
#include "RenderCore/ShaderCompiler.h"
#include "RHI/Pipeline.h"

#include <condition_variable>
#include <mutex>

struct PShaderDesc
{
    PString VirtualPath;
    PString EntryPoint;
    PShaderStage Stage = PShaderStage::Vertex;
    PArray<PShaderDefine> Defines;

    // See PShaderDefine::GetText().
    PString GetDefineText() const;

    uint64 GetHash() const;
    friend bool operator==(const PShaderDesc&, const PShaderDesc&) = default;
};

// The last bytecode that compiled, and the error of the last compile.
class PShader
{
public:
    explicit PShader(const PShaderDesc& InDesc);

    const PShaderDesc& GetDesc() const;

    // False until the first successful compile.
    bool HasBytecode() const;

    // Valid until the shader is compiled again.
    PShaderBytecode GetBytecode() const;

    // Of the bytecode GetBytecode() returns. Empty until the first compile is applied.
    const PShaderReflection& GetReflection() const;

    // Starts at 0 and grows each time the bytecode or the reflection changes.
    uint32 GetVersion() const;

    // The bytecode that waits to be applied, and the version it will have. The current ones if none waits.
    PShaderBytecode GetNextBytecode() const;
    uint32 GetNextVersion() const;

    // Empty if the last compile succeeded.
    const PString& GetError() const;

    // The files read by the last successful compile.
    const PArray<PShaderDependency>& GetDependencies() const;

    // False after every PShaderLibrary::Load() of the shader was matched by a Release().
    bool IsUsed() const;

    // True while a compile of this shader is queued or running.
    bool IsCompiling() const;

    // True while a new bytecode waits to be applied.
    bool HasPendingBytecode() const;

private:
    friend class PShaderLibrary;

    PShaderDesc Desc;
    PArray<uint8> Bytecode;
    PShaderReflection Reflection;
    PArray<uint8> PendingBytecode;
    PShaderReflection PendingReflection;
    PArray<PShaderDependency> Dependencies;
    PString Error;
    uint32 Version = 0;
    uint32 PendingVersion = 0;

    // Of every bytecode so far, also the ones that were replaced before they were applied.
    uint32 LastVersion = 0;
    int32 UserCount = 0;
    bool bCompiling = false;

    // The files changed after the running compile was requested, so its result is useless.
    bool bCompileAgain = false;
};

using PShaderHandle = PHandle<PShader>;

class PJobQueue;
class PShaderCache;

// Owns the shaders of the engine and compiles them in the background. Results are kept on the disk. Use it only on the
// thread that runs the frames.
class PShaderLibrary
{
public:
    // Both must outlive the library.
    PShaderLibrary(const PShaderCompiler& InCompiler, PJobQueue& InJobQueue);

    // Waits for the compiles that are queued or running.
    ~PShaderLibrary();

    PShaderLibrary(const PShaderLibrary&) = delete;
    PShaderLibrary& operator=(const PShaderLibrary&) = delete;

    // Counts one user of the shader. Returns at once, with the handle of the same shader if there is one. The handle is
    // valid even if the compile fails. The shader has no bytecode until its compile is applied.
    PShaderHandle Load(const PShaderDesc& Desc);

    // Ends one use. A shader without users is not compiled again and its error is not counted, until Load() is called
    // with the same description. Its handle and its bytecode stay.
    void Release(PShaderHandle Handle);

    // Shaders are never unloaded, so the reference stays valid.
    const PShader& GetShader(PShaderHandle Handle) const;

    // Returns at once. Shaders that fail keep the last bytecode.
    void RecompileAll();

    // Recompiles the shaders that read any of these files, and the shaders that failed the last time. Returns at once.
    void RecompileChanged(const PArray<PString>& VirtualPaths);

    // Call once per frame, outside PDevice::BeginFrame() and EndFrame().
    void Tick();

    // Waits for every compile, then applies the results whatever the apply mode is.
    void Flush();

    // Results that replace a bytecode are applied together when no compile is running, or wait for ApplyPending().
    void SetAutoApply(bool bInAutoApply);

    // Tick() asks it before it applies results, and waits while it returns false.
    void SetApplyCondition(PFunction<bool()> InApplyCondition);
    bool IsAutoApply() const;

    // Applies the waiting results once no compile is running.
    void ApplyPending();

    int32 GetCompilingCount() const;
    int32 GetPendingCount() const;

    // Includes the shaders without users.
    int32 GetShaderCount() const;

    // The number of used shaders that failed to compile the last time.
    int32 GetErrorCount() const;

    // Since the library was created.
    int32 GetCompileCount() const;
    int32 GetCacheHitCount() const;

    // In the order of the first Load(). Includes the shaders without users.
    const PArray<PShaderHandle>& GetShaders() const;

private:
    struct PCompileResult
    {
        PShaderHandle Handle;
        PResult<PCompiledShader> Shader;
        bool bFromCache = false;
    };

    void RequestCompile(PShaderHandle Handle);
    void AddJob(PShaderHandle Handle);

    // Reads the shader from the cache if the sources have not changed. Runs on the threads of the job queue.
    PCompileResult Compile(PShaderHandle Handle, const PShaderCompileDesc& Desc) const;

    // Empty if there is no new result. With bWait, waits for one.
    PArray<PCompileResult> TakeResults(bool bWait);
    void ProcessResults(PArray<PCompileResult> NewResults);
    void ProcessResult(PShader& Shader, PResult<PCompiledShader> Result);
    void ApplyIfReady();
    void Apply();

    const PShaderCompiler& Compiler;
    PJobQueue& JobQueue;
    PUniquePtr<PShaderCache> Cache;
    PArray<PUniquePtr<PShader>> Shaders;
    PArray<PShaderHandle> Handles;
    PMap<PShaderDesc, PShaderHandle> HandlesByDesc;
    int32 CompileCount = 0;
    int32 CacheHitCount = 0;

    bool bAutoApply = true;
    bool bApplyRequested = false;
    PFunction<bool()> ApplyCondition;
    int32 CompilingCount = 0;

    // For the log, since a compile was requested while there was none.
    struct PBatch
    {
        double StartSeconds = 0.0;
        int32 CompileCount = 0;
        int32 CacheHitCount = 0;
        int32 ChangedCount = 0;
        int32 FailedCount = 0;
    };
    PBatch Batch;

    // The only members that the threads of the job queue write.
    std::mutex ResultMutex;
    std::condition_variable ResultAdded;
    PArray<PCompileResult> Results;
};
