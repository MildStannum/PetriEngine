#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"
#include "RenderCore/ShaderCompiler.h"

struct PCachedShader
{
    PArray<uint8> Bytecode;
    PArray<PShaderDependency> Dependencies;
    PString Warnings;
    PShaderReflection Reflection;
};

// Keeps compiled shaders on the disk, one file for each cache key. Has no state, so any thread can use it.
class PShaderCache
{
public:
    // Increase it when the layout of the files changes.
    static constexpr uint32 FormatVersion = 3;

    explicit PShaderCache(const PPath& InDirectory);

    // Fails if there is no file, or a source file has changed. The error text is empty for such a plain miss.
    PResult<PCachedShader> Find(PStringView CacheKey) const;

    // Replaces the file of the key.
    void Store(PStringView CacheKey, const PCompiledShader& Shader) const;

private:
    PPath GetFile(PStringView CacheKey) const;

    PPath Directory;
};
