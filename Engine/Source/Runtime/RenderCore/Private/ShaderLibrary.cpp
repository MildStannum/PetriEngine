#include "RenderCore/ShaderLibrary.h"

#include "Core/Assert.h"
#include "Core/Misc/Hash.h"
#include "Core/Platform/PlatformTime.h"
#include "RenderCore/RenderCoreLog.h"

#include <utility>

namespace
{
uint64 HashString(const PString& Text)
{
    return PHash::HashBytes(Text.CStr(), static_cast<uint64>(Text.Length()));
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

const PArray<PString>& PShader::GetDependencies() const
{
    return Dependencies;
}

PShaderLibrary::PShaderLibrary(const PShaderCompiler& InCompiler) : Compiler(InCompiler)
{
}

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
    const double StartSeconds = PPlatformTime::GetSeconds();
    int32 ChangedCount = 0;
    for (const PUniquePtr<PShader>& Shader : Shaders)
    {
        if (Compile(*Shader))
        {
            ++ChangedCount;
            PE_LOG(LogShader, Info, "Changed {} ({})", Shader->Desc.VirtualPath, Shader->Desc.EntryPoint);
        }
    }
    PE_LOG(
        LogShader,
        Info,
        "Recompiled {} shaders in {:.1f} ms: {} changed, {} failed",
        Shaders.Num(),
        (PPlatformTime::GetSeconds() - StartSeconds) * 1000.0,
        ChangedCount,
        GetErrorCount());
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

const PArray<PShaderHandle>& PShaderLibrary::GetShaders() const
{
    return Handles;
}

bool PShaderLibrary::Compile(PShader& Shader) const
{
    PShaderCompileDesc Desc;
    Desc.VirtualPath = Shader.Desc.VirtualPath;
    Desc.EntryPoint = Shader.Desc.EntryPoint;
    Desc.Stage = Shader.Desc.Stage;
    Desc.Defines = Shader.Desc.Defines;

    PResult<PCompiledShader> Result = Compiler.Compile(Desc);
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
