#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "RenderCore/ShaderCompiler.h"
#include "RHI/Pipeline.h"

struct PShaderDesc
{
    PString VirtualPath;
    PString EntryPoint;
    PShaderStage Stage = PShaderStage::Vertex;
    PArray<PShaderDefine> Defines;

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

    // Starts at 0 and grows each time the bytecode changes.
    uint32 GetVersion() const;

    // Empty if the last compile succeeded.
    const PString& GetError() const;

    // The files read by the last successful compile.
    const PArray<PShaderDependency>& GetDependencies() const;

private:
    friend class PShaderLibrary;

    PShaderDesc Desc;
    PArray<uint8> Bytecode;
    PArray<PShaderDependency> Dependencies;
    PString Error;
    uint32 Version = 0;
};

using PShaderHandle = PHandle<PShader>;

class PShaderCache;

// Owns the shaders of the engine and compiles them again when asked. Results are kept on the disk. Not thread-safe.
class PShaderLibrary
{
public:
    // Compiler must outlive the library.
    explicit PShaderLibrary(const PShaderCompiler& InCompiler);
    ~PShaderLibrary();

    PShaderLibrary(const PShaderLibrary&) = delete;
    PShaderLibrary& operator=(const PShaderLibrary&) = delete;

    // Compiles the shader now, or returns the handle of the same one. The handle is valid even if the compile fails.
    PShaderHandle Load(const PShaderDesc& Desc);

    // Shaders are never unloaded, so the reference stays valid.
    const PShader& GetShader(PShaderHandle Handle) const;

    // Shaders that fail keep the last bytecode.
    void RecompileAll();

    // Recompiles the shaders that read any of these files, and the shaders that failed the last time.
    void RecompileChanged(const PArray<PString>& VirtualPaths);

    int32 GetShaderCount() const;

    // The number of shaders that failed to compile the last time.
    int32 GetErrorCount() const;

    // Since the library was created.
    int32 GetCompileCount() const;
    int32 GetCacheHitCount() const;

    // In the order of Load().
    const PArray<PShaderHandle>& GetShaders() const;

private:
    void Recompile(const PArray<PShader*>& Targets, PStringView Reason);

    // Returns whether the bytecode changed.
    bool Compile(PShader& Shader);

    // Reads the result from the cache if the sources have not changed.
    PResult<PCompiledShader> FindOrCompile(const PShaderDesc& Desc);

    const PShaderCompiler& Compiler;
    PUniquePtr<PShaderCache> Cache;
    PArray<PUniquePtr<PShader>> Shaders;
    PArray<PShaderHandle> Handles;
    PMap<PShaderDesc, PShaderHandle> HandlesByDesc;
    int32 CompileCount = 0;
    int32 CacheHitCount = 0;
};
