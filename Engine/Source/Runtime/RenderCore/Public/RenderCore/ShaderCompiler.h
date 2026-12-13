#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Result.h"
#include "RenderCore/ShaderReflection.h"

enum class PShaderStage : uint8
{
    Vertex,
    Pixel,
    Compute,
};

struct PShaderDefine
{
    PString Name;

    // May be empty.
    PString Value;

    // Such as " [NAME=VALUE]", for messages that must tell the variants of a shader apart. Empty without defines.
    static PString GetText(const PArray<PShaderDefine>& Defines);

    friend bool operator==(const PShaderDefine&, const PShaderDefine&) = default;
};

struct PShaderCompileDesc
{
    // Names the shader in messages and is the base of relative includes.
    PString VirtualPath;

    // Compiled instead of the file when not empty. The file does not have to exist then.
    PString Source;

    PString EntryPoint;
    PShaderStage Stage = PShaderStage::Vertex;
    PArray<PShaderDefine> Defines;

    // Lets graphics debuggers show the HLSL source.
    bool bDebugInfo = PE_BUILD_DEBUG;
};

struct PShaderDependency
{
    PString VirtualPath;

    // Of the bytes the compiler read.
    uint64 Size = 0;
    uint64 Hash = 0;
};

struct PCompiledShader
{
    // Signed DXIL.
    PArray<uint8> Bytecode;

    // The shader itself, then every included file.
    PArray<PShaderDependency> Dependencies;

    PString Warnings;
    PShaderReflection Reflection;
};

// Compiles HLSL with DXC for Shader Model 6.6. Matrices are row-major.
class PShaderCompiler
{
public:
    PShaderCompiler();

    // Logs errors and warnings. Thread-safe.
    PResult<PCompiledShader> Compile(const PShaderCompileDesc& Desc) const;

    // The version of DXC, the virtual path and every argument Compile() passes for Desc. Thread-safe.
    PString GetCacheKey(const PShaderCompileDesc& Desc) const;

    // The size and the hash of a source file, read the way Compile() reads it.
    static PResult<PShaderDependency> ReadDependency(PStringView VirtualPath);

    // The version of DXC.
    const PString& GetVersion() const;

private:
    PString Version;
};
