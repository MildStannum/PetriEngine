#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Result.h"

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

struct PCompiledShader
{
    // Signed DXIL.
    PArray<uint8> Bytecode;

    // Virtual paths of the shader itself, then of every included file.
    PArray<PString> Dependencies;

    PString Warnings;
};

// Compiles HLSL with DXC for Shader Model 6.6. Matrices are row-major.
class PShaderCompiler
{
public:
    PShaderCompiler();

    // Logs errors and warnings. Thread-safe.
    PResult<PCompiledShader> Compile(const PShaderCompileDesc& Desc) const;

    // The version of DXC.
    const PString& GetVersion() const;

private:
    PString Version;
};
