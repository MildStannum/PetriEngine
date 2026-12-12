#include "RenderCore/ShaderCompiler.h"

#include "Core/Containers/WideString.h"
#include "Core/Misc/Hash.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/HResult.h"
#include "RenderCore/RenderCoreLog.h"
#include "RHI/ComPtr.h"

#include <combaseapi.h>
#include <dxcapi.h>
#include <Windows.h>

#include <cstring>
#include <utility>

#pragma comment(lib, "dxcompiler.lib")

namespace
{
const char* GetProfile(PShaderStage Stage)
{
    switch (Stage)
    {
        case PShaderStage::Vertex:
            return "vs_6_6";
        case PShaderStage::Pixel:
            return "ps_6_6";
        case PShaderStage::Compute:
            return "cs_6_6";
    }
    return "";
}

// Returns the text that is passed to DXC.
PResult<PString> ReadSource(PStringView VirtualPath)
{
    const PResult<PPath> Path = PPaths::ToRealPath(VirtualPath);
    return Path.IsOk() ? PFileSystem::ReadText(Path.GetValue()) : PResult<PString>(PError{Path.GetError()});
}

PShaderDependency MakeDependency(PStringView VirtualPath, const PString& Source)
{
    const uint64 Size = static_cast<uint64>(Source.Length());
    return {PString(VirtualPath), Size, PHash::HashBytes(Source.CStr(), Size)};
}

// DXC decides where to search and asks for one candidate file at a time.
// It lives on the stack for one compilation, so it does not count references.
class PIncludeHandler final : public IDxcIncludeHandler
{
public:
    PIncludeHandler(IDxcUtils& InUtils, const PString& InMainPath, const PString& InMainSource)
        : Utils(InUtils),
          MainPath(ToVirtualPath(InMainPath)),
          MainSource(InMainSource)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID Id, void** Object) override
    {
        if (Id == __uuidof(IUnknown) || Id == __uuidof(IDxcIncludeHandler))
        {
            *Object = static_cast<IDxcIncludeHandler*>(this);
            return S_OK;
        }
        *Object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return 1;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        return 1;
    }

    HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR Candidate, IDxcBlob** Blob) override
    {
        const PString VirtualPath = ToVirtualPath(PWideString::ToUtf8(Candidate));
        // DXC asks for the main file again to quote it in an error when its name is not ASCII.
        if (VirtualPath == MainPath)
        {
            return CreateBlob(MainSource, Blob);
        }

        // The file may have changed since it was read, so a second read could not match the hash of the first.
        for (const PInclude& Include : Includes)
        {
            if (Include.Dependency.VirtualPath == VirtualPath)
            {
                return CreateBlob(Include.Source, Blob);
            }
        }

        const PResult<PString> Source = ReadSource(VirtualPath);
        if (!Source.IsOk())
        {
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        }

        Includes.Add({MakeDependency(VirtualPath, Source.GetValue()), Source.GetValue()});
        return CreateBlob(Source.GetValue(), Blob);
    }

    void AppendDependencies(PArray<PShaderDependency>& OutDependencies) const
    {
        for (const PInclude& Include : Includes)
        {
            OutDependencies.Add(Include.Dependency);
        }
    }

private:
    struct PInclude
    {
        PShaderDependency Dependency;
        PString Source;
    };

    // DXC turns "/Project/A.hlsl" into ".\Project\A.hlsl".
    static PString ToVirtualPath(const PString& Name)
    {
        const PString Path = PPath(Name).GetNormalized().ToString();
        return PStringView(Path).StartsWith("/") ? Path : "/" + Path;
    }

    HRESULT CreateBlob(const PString& Text, IDxcBlob** Blob) const
    {
        PComPtr<IDxcBlobEncoding> Encoded;
        const HRESULT Result = Utils.CreateBlob(Text.CStr(), Text.Length(), DXC_CP_UTF8, Encoded.GetAddressOf());
        return SUCCEEDED(Result) ? Encoded->QueryInterface(IID_PPV_ARGS(Blob)) : Result;
    }

    IDxcUtils& Utils;
    PString MainPath;
    const PString& MainSource;
    PArray<PInclude> Includes;
};

// DXC writes a file found from the virtual root as "./Project/A.hlsl",
// and one found from the include directory as ".//Engine/Shaders/Public\\A.hlsl".
PString FixPaths(PStringView Text)
{
    PString Result;
    Result.Reserve(Text.Length());
    bool bNameCanStart = true;
    bool bInName = false;
    for (int32 Index = 0; Index < Text.Length(); ++Index)
    {
        const PStringView Rest = Text.RightChop(Index);
        if (bNameCanStart)
        {
            const int32 PrefixLength = Rest.StartsWith(".//") ? 2 : 1;
            const PStringView Name = Rest.StartsWith("./") ? Rest.RightChop(PrefixLength) : PStringView();
            if (Name.StartsWith("/Engine/") || Name.StartsWith("/Project/"))
            {
                bInName = true;
                Index += PrefixLength;
            }
        }
        const char Character = Text[Index];
        bInName = bInName && Character != ':' && Character != '\n';
        bNameCanStart = Character == '\n' || Character == ' ';
        Result.Append(bInName && Character == '\\' ? PStringView("/") : PStringView(Text.GetData() + Index, 1));
    }
    return Result;
}

PResult<PString> LoadMainSource(const PShaderCompileDesc& Desc)
{
    if (Desc.Source.IsEmpty())
    {
        return ReadSource(Desc.VirtualPath);
    }
    const PResult<PPath> Path = PPaths::ToRealPath(Desc.VirtualPath);
    return Path.IsOk() ? PResult<PString>(Desc.Source) : PError{Path.GetError()};
}

// The arguments of DXC. The first is the name of the shader.
PArray<PString> GetArguments(const PShaderCompileDesc& Desc)
{
    PArray<PString> Arguments = {
        Desc.VirtualPath,
        "-T",
        GetProfile(Desc.Stage),
        "-E",
        Desc.EntryPoint,
        "-Zpr",
        "-I",
        "/Engine/Shaders/Public",
        // Finds includes that are written as virtual paths.
        "-I",
        "/",
    };
    for (const PShaderDefine& Define : Desc.Defines)
    {
        Arguments.Add("-D");
        Arguments.Add(Define.Value.IsEmpty() ? Define.Name : Define.Name + "=" + Define.Value);
    }
    if (Desc.bDebugInfo)
    {
        Arguments.Add("-Zi");
        Arguments.Add("-Qembed_debug");
    }
    return Arguments;
}

PResult<PCompiledShader> CompileSource(const PShaderCompileDesc& Desc, const PString& Source)
{
    // DXC objects must not be shared between threads, so each compilation has its own.
    PComPtr<IDxcUtils> Utils;
    PComPtr<IDxcCompiler3> Compiler;
    PE_CHECK_HR(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(Utils.GetAddressOf())));
    PE_CHECK_HR(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(Compiler.GetAddressOf())));

    PArray<PWideString> Arguments;
    for (const PString& Argument : GetArguments(Desc))
    {
        Arguments.Emplace(Argument);
    }
    PArray<const wchar_t*> ArgumentPointers;
    for (const PWideString& Argument : Arguments)
    {
        ArgumentPointers.Add(Argument.CStr());
    }

    PIncludeHandler IncludeHandler(*Utils.Get(), Desc.VirtualPath, Source);
    const DxcBuffer Buffer = {Source.CStr(), static_cast<SIZE_T>(Source.Length()), DXC_CP_UTF8};
    PComPtr<IDxcResult> Result;
    PE_CHECK_HR(Compiler->Compile(
        &Buffer,
        ArgumentPointers.GetData(),
        ArgumentPointers.Num(),
        &IncludeHandler,
        IID_PPV_ARGS(Result.GetAddressOf())));

    // Holds both errors and warnings.
    PComPtr<IDxcBlobUtf8> Messages;
    PE_CHECK_HR(Result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(Messages.GetAddressOf()), nullptr));
    PString Text = FixPaths(PStringView(Messages->GetStringPointer(), static_cast<int32>(Messages->GetStringLength())));

    HRESULT Status = S_OK;
    PE_CHECK_HR(Result->GetStatus(&Status));
    if (FAILED(Status))
    {
        return PError{std::move(Text)};
    }

    PComPtr<IDxcBlob> Object;
    PE_CHECK_HR(Result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(Object.GetAddressOf()), nullptr));

    PCompiledShader Shader;
    Shader.Bytecode.SetNum(static_cast<int32>(Object->GetBufferSize()));
    std::memcpy(Shader.Bytecode.GetData(), Object->GetBufferPointer(), Object->GetBufferSize());
    Shader.Dependencies.Add(MakeDependency(Desc.VirtualPath, Source));
    IncludeHandler.AppendDependencies(Shader.Dependencies);
    Shader.Warnings = std::move(Text);
    return Shader;
}
}

PShaderCompiler::PShaderCompiler()
{
    PComPtr<IDxcVersionInfo3> Info;
    PE_CHECK_HR(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(Info.GetAddressOf())));
    char* Text = nullptr;
    PE_CHECK_HR(Info->GetCustomVersionString(&Text));
    Version = Text;
    CoTaskMemFree(Text);
    PE_LOG(LogShader, Info, "DXC: {}", Version);
}

PResult<PCompiledShader> PShaderCompiler::Compile(const PShaderCompileDesc& Desc) const
{
    PE_ASSERT(!Desc.VirtualPath.IsEmpty());
    PE_ASSERT(!Desc.EntryPoint.IsEmpty());

    const PResult<PString> Source = LoadMainSource(Desc);
    PResult<PCompiledShader> Shader = Source.IsOk() ? CompileSource(Desc, Source.GetValue())
                                                    : PResult<PCompiledShader>(PError{Source.GetError()});
    if (!Shader.IsOk())
    {
        PE_LOG(
            LogShader, Error, "Failed to compile {} ({}):\n{}", Desc.VirtualPath, Desc.EntryPoint, Shader.GetError());
        return Shader;
    }

    const PString& Warnings = Shader.GetValue().Warnings;
    if (!Warnings.IsEmpty())
    {
        PE_LOG(LogShader, Warning, "Compiled {} ({}) with warnings:\n{}", Desc.VirtualPath, Desc.EntryPoint, Warnings);
    }
    else
    {
        PE_LOG(LogShader, Verbose, "Compiled {} ({})", Desc.VirtualPath, Desc.EntryPoint);
    }
    return Shader;
}

PString PShaderCompiler::GetCacheKey(const PShaderCompileDesc& Desc) const
{
    PString Key = "DXC " + Version;
    for (const PString& Argument : GetArguments(Desc))
    {
        Key += "\n" + Argument;
    }
    return Key;
}

PResult<PShaderDependency> PShaderCompiler::ReadDependency(PStringView VirtualPath)
{
    const PResult<PString> Source = ReadSource(VirtualPath);
    if (!Source.IsOk())
    {
        return PError{Source.GetError()};
    }
    return MakeDependency(VirtualPath, Source.GetValue());
}

const PString& PShaderCompiler::GetVersion() const
{
    return Version;
}
