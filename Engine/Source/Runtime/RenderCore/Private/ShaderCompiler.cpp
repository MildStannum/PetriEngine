#include "RenderCore/ShaderCompiler.h"

#include "Core/Containers/WideString.h"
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
const wchar_t* GetProfile(PShaderStage Stage)
{
    switch (Stage)
    {
        case PShaderStage::Vertex:
            return L"vs_6_6";
        case PShaderStage::Pixel:
            return L"ps_6_6";
        case PShaderStage::Compute:
            return L"cs_6_6";
    }
    return L"";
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

        const PResult<PPath> Path = PPaths::ToRealPath(VirtualPath);
        if (!Path.IsOk())
        {
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        }
        const PResult<PString> Source = PFileSystem::ReadText(Path.GetValue());
        if (!Source.IsOk())
        {
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        }

        if (!Includes.Contains(VirtualPath))
        {
            Includes.Add(VirtualPath);
        }
        return CreateBlob(Source.GetValue(), Blob);
    }

    const PArray<PString>& GetIncludes() const
    {
        return Includes;
    }

private:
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
    PArray<PString> Includes;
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
    const PResult<PPath> Path = PPaths::ToRealPath(Desc.VirtualPath);
    if (!Path.IsOk())
    {
        return PError{Path.GetError()};
    }
    return Desc.Source.IsEmpty() ? PFileSystem::ReadText(Path.GetValue()) : PResult<PString>(Desc.Source);
}

PResult<PCompiledShader> CompileSource(const PShaderCompileDesc& Desc, const PString& Source)
{
    // DXC objects must not be shared between threads, so each compilation has its own.
    PComPtr<IDxcUtils> Utils;
    PComPtr<IDxcCompiler3> Compiler;
    PE_CHECK_HR(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(Utils.GetAddressOf())));
    PE_CHECK_HR(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(Compiler.GetAddressOf())));

    const PWideString Name(Desc.VirtualPath);
    const PWideString EntryPoint(Desc.EntryPoint);
    PArray<PWideString> Defines;
    for (const PShaderDefine& Define : Desc.Defines)
    {
        Defines.Emplace(Define.Value.IsEmpty() ? Define.Name : Define.Name + "=" + Define.Value);
    }

    PArray<const wchar_t*> Arguments = {
        Name.CStr(),
        L"-T",
        GetProfile(Desc.Stage),
        L"-E",
        EntryPoint.CStr(),
        L"-Zpr",
        L"-I",
        L"/Engine/Shaders/Public",
        // Finds includes that are written as virtual paths.
        L"-I",
        L"/",
    };
    for (const PWideString& Define : Defines)
    {
        Arguments.Add(L"-D");
        Arguments.Add(Define.CStr());
    }
    if (Desc.bDebugInfo)
    {
        Arguments.Add(L"-Zi");
        Arguments.Add(L"-Qembed_debug");
    }

    PIncludeHandler IncludeHandler(*Utils.Get(), Desc.VirtualPath, Source);
    const DxcBuffer Buffer = {Source.CStr(), static_cast<SIZE_T>(Source.Length()), DXC_CP_UTF8};
    PComPtr<IDxcResult> Result;
    PE_CHECK_HR(Compiler->Compile(
        &Buffer, Arguments.GetData(), Arguments.Num(), &IncludeHandler, IID_PPV_ARGS(Result.GetAddressOf())));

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
    Shader.Dependencies.Add(Desc.VirtualPath);
    Shader.Dependencies.Append(IncludeHandler.GetIncludes());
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

const PString& PShaderCompiler::GetVersion() const
{
    return Version;
}
