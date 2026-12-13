#include "RenderCore/ShaderCompiler.h"

#include "Core/Containers/WideString.h"
#include "Core/Misc/Hash.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/HResult.h"
#include "RenderCore/RenderCoreLog.h"
#include "RHI/ComPtr.h"

#include <combaseapi.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <Windows.h>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <utility>

#pragma comment(lib, "dxcompiler.lib")

namespace
{
// Shaders that read it declare parameters.
constexpr const char* ParameterFile = "/Engine/Shaders/Public/ShaderParameters.hlsl";

// Where ShaderParameters.hlsl puts the parameters for PE_REFLECT_PARAMETERS.
constexpr UINT ParameterRegister = 4;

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

bool HasDependency(const PArray<PShaderDependency>& Dependencies, PStringView VirtualPath)
{
    for (const PShaderDependency& Dependency : Dependencies)
    {
        if (PStringView(Dependency.VirtualPath).EqualsIgnoreCase(VirtualPath))
        {
            return true;
        }
    }
    return false;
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

PShaderBaseType GetBaseType(const D3D12_SHADER_TYPE_DESC& Desc)
{
    if (Desc.Class == D3D_SVC_STRUCT)
    {
        return PShaderBaseType::Other;
    }
    switch (Desc.Type)
    {
        case D3D_SVT_FLOAT:
            return PShaderBaseType::Float;
        case D3D_SVT_INT:
            return PShaderBaseType::Int;
        case D3D_SVT_UINT:
            return PShaderBaseType::Uint;
        case D3D_SVT_BOOL:
            return PShaderBaseType::Bool;
        default:
            return PShaderBaseType::Other;
    }
}

PShaderVariable MakeVariable(PStringView Name, const D3D12_SHADER_TYPE_DESC& Type)
{
    PShaderVariable Variable;
    Variable.Name = PString(Name);
    // DXC calls a scalar uint by its old name.
    Variable.TypeName = PStringView(Type.Name) == "dword" ? "uint" : Type.Name;
    Variable.BaseType = GetBaseType(Type);
    if (Variable.BaseType != PShaderBaseType::Other)
    {
        Variable.Rows = static_cast<uint8>(Type.Rows);
        Variable.Columns = static_cast<uint8>(Type.Columns);
    }
    Variable.ArrayCount = Type.Elements;
    return Variable;
}

PShaderVariable ReadVariable(ID3D12ShaderReflectionVariable& Source)
{
    D3D12_SHADER_VARIABLE_DESC Desc = {};
    D3D12_SHADER_TYPE_DESC Type = {};
    PE_CHECK_HR(Source.GetDesc(&Desc));
    PE_CHECK_HR(Source.GetType()->GetDesc(&Type));

    PShaderVariable Variable = MakeVariable(Desc.Name, Type);
    Variable.Offset = Desc.StartOffset;
    Variable.Size = Desc.Size;
    return Variable;
}

PResult<PComPtr<ID3D12ShaderReflection>> OpenReflection(IDxcUtils& Utils, IDxcResult& Result)
{
    PComPtr<IDxcBlob> Data;
    HRESULT Status = Result.GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(Data.GetAddressOf()), nullptr);
    if (FAILED(Status) || Data.Get() == nullptr)
    {
        return PError{"DXC returned no reflection"};
    }
    const DxcBuffer Buffer = {Data->GetBufferPointer(), Data->GetBufferSize(), DXC_CP_ACP};
    PComPtr<ID3D12ShaderReflection> Source;
    Status = Utils.CreateReflection(&Buffer, IID_PPV_ARGS(Source.GetAddressOf()));
    if (FAILED(Status))
    {
        return PError{PString::Format("Failed to read the reflection (0x{:08X})", static_cast<uint32>(Status))};
    }
    return Source;
}

PResult<PShaderReflection> ReadReflection(IDxcUtils& Utils, IDxcResult& Result)
{
    const PResult<PComPtr<ID3D12ShaderReflection>> Opened = OpenReflection(Utils, Result);
    if (!Opened.IsOk())
    {
        return PError{Opened.GetError()};
    }
    ID3D12ShaderReflection* Source = Opened.GetValue().Get();

    D3D12_SHADER_DESC Desc = {};
    PE_CHECK_HR(Source->GetDesc(&Desc));
    PShaderReflection Reflection;
    for (UINT Index = 0; Index < Desc.BoundResources; ++Index)
    {
        D3D12_SHADER_INPUT_BIND_DESC Binding = {};
        PE_CHECK_HR(Source->GetResourceBindingDesc(Index, &Binding));
        if (Binding.Type != D3D_SIT_CBUFFER)
        {
            continue;
        }

        ID3D12ShaderReflectionConstantBuffer* BufferSource = Source->GetConstantBufferByName(Binding.Name);
        D3D12_SHADER_BUFFER_DESC BufferDesc = {};
        PE_CHECK_HR(BufferSource->GetDesc(&BufferDesc));
        PShaderConstantBuffer& ConstantBuffer = Reflection.ConstantBuffers.Emplace();
        ConstantBuffer.Name = Binding.Name;
        ConstantBuffer.Register = Binding.BindPoint;
        for (UINT VariableIndex = 0; VariableIndex < BufferDesc.Variables; ++VariableIndex)
        {
            const PShaderVariable& Variable = ConstantBuffer.Variables[ConstantBuffer.Variables.Add(
                ReadVariable(*BufferSource->GetVariableByIndex(VariableIndex)))];
            ConstantBuffer.Size = std::max(ConstantBuffer.Size, Variable.Offset + Variable.Size);
        }
    }
    uint32(&GroupSize)[3] = Reflection.ThreadGroupSize;
    Source->GetThreadGroupSize(&GroupSize[0], &GroupSize[1], &GroupSize[2]);
    Reflection.ConstantBuffers.Sort(
        [](const PShaderConstantBuffer& A, const PShaderConstantBuffer& B)
        {
            return A.Register < B.Register;
        });
    return Reflection;
}

// The parameters as ShaderParameters.hlsl writes them for PE_REFLECT_PARAMETERS. Only fills the variables.
PResult<PArray<PShaderParameter>> ReadParameters(IDxcUtils& Utils, IDxcResult& Result, uint32& OutSize)
{
    const PResult<PComPtr<ID3D12ShaderReflection>> Opened = OpenReflection(Utils, Result);
    if (!Opened.IsOk())
    {
        return PError{Opened.GetError()};
    }
    ID3D12ShaderReflection* Source = Opened.GetValue().Get();

    PArray<PShaderParameter> Parameters;
    D3D12_SHADER_DESC Desc = {};
    PE_CHECK_HR(Source->GetDesc(&Desc));
    for (UINT Index = 0; Index < Desc.BoundResources; ++Index)
    {
        D3D12_SHADER_INPUT_BIND_DESC Binding = {};
        PE_CHECK_HR(Source->GetResourceBindingDesc(Index, &Binding));
        if (Binding.Type != D3D_SIT_CBUFFER || Binding.BindPoint != ParameterRegister)
        {
            continue;
        }

        // A ConstantBuffer has one variable, which is the struct.
        ID3D12ShaderReflectionVariable* Group = Source->GetConstantBufferByName(Binding.Name)->GetVariableByIndex(0);
        OutSize = ReadVariable(*Group).Size;
        D3D12_SHADER_TYPE_DESC GroupType = {};
        PE_CHECK_HR(Group->GetType()->GetDesc(&GroupType));
        for (UINT Member = 0; Member < GroupType.Members; ++Member)
        {
            D3D12_SHADER_TYPE_DESC Type = {};
            PE_CHECK_HR(Group->GetType()->GetMemberTypeByIndex(Member)->GetDesc(&Type));
            PShaderVariable& Variable = Parameters.Emplace().Variable;
            Variable = MakeVariable(Group->GetType()->GetMemberTypeName(Member), Type);
            Variable.Offset = Type.Offset;
            // Every row of a matrix starts a new register of 16 bytes.
            Variable.Size = (Variable.Rows - 1) * 16 + Variable.Columns * 4;
        }
    }
    return Parameters;
}

PString Trim(PStringView Text)
{
    const auto IsSpace = [](char Character)
    {
        return Character == ' ' || Character == '\t' || Character == '\n' || Character == '\r';
    };
    while (!Text.IsEmpty() && IsSpace(Text[0]))
    {
        Text = Text.RightChop(1);
    }
    while (!Text.IsEmpty() && IsSpace(Text[Text.Length() - 1]))
    {
        Text = Text.LeftChop(1);
    }
    return PString(Text);
}

// Does not skip empty parts.
PArray<PString> Split(PStringView Text, char Separator)
{
    PArray<PString> Parts;
    int32 Start = 0;
    for (int32 Index = 0; Index <= Text.Length(); ++Index)
    {
        if (Index == Text.Length() || Text[Index] == Separator)
        {
            Parts.Add(Trim(PStringView(Text.GetData() + Start, Index - Start)));
            Start = Index + 1;
        }
    }
    return Parts;
}

bool ParseNumber(const PString& Text, double& OutValue)
{
    if (Text == PString("true") || Text == PString("false"))
    {
        OutValue = Text == PString("true") ? 1.0 : 0.0;
        return true;
    }

    PStringView Digits = Text;
    for (const char* Suffix : {"f", "F", "u", "U"})
    {
        if (Digits.EndsWith(Suffix))
        {
            Digits = Digits.LeftChop(1);
            break;
        }
    }
    if (Digits.StartsWith("+"))
    {
        Digits = Digits.RightChop(1);
    }
    // std::from_chars() also reads "inf" and "nan".
    const char First = Digits.IsEmpty() ? '\0' : Digits[Digits[0] == '-' && Digits.Length() > 1 ? 1 : 0];
    if (First != '.' && (First < '0' || First > '9'))
    {
        return false;
    }
    const std::from_chars_result Result = std::from_chars(Digits.Begin(), Digits.End(), OutValue);
    return Result.ec == std::errc() && Result.ptr == Digits.End();
}

// Either one number for all components, or one for each of them in parentheses.
bool ParseDefault(const PString& Text, int32 ComponentCount, PArray<double>& OutValues)
{
    PStringView Numbers = Text;
    const bool bParentheses = Numbers.StartsWith("(") && Numbers.EndsWith(")") && Numbers.Length() > 1;
    if (bParentheses)
    {
        Numbers = Numbers.RightChop(1).LeftChop(1);
    }
    const PArray<PString> Parts = Split(Numbers, ',');
    if (Parts.Num() != (bParentheses ? ComponentCount : 1))
    {
        return false;
    }
    for (const PString& Part : Parts)
    {
        double Value = 0.0;
        if (!ParseNumber(Part, Value))
        {
            return false;
        }
        OutValues.Add(Value);
    }
    while (OutValues.Num() < ComponentCount)
    {
        OutValues.Add(double(OutValues[0]));
    }
    return true;
}

bool ParseDefaultTexture(const PString& Text, PShaderDefaultTexture& OutTexture)
{
    if (Text == PString("White"))
    {
        OutTexture = PShaderDefaultTexture::White;
        return true;
    }
    if (Text == PString("Black"))
    {
        OutTexture = PShaderDefaultTexture::Black;
        return true;
    }
    OutTexture = PShaderDefaultTexture::Normal;
    return Text == PString("Normal");
}

// Reads one marker that ShaderParameters.hlsl writes for PE_LIST_PARAMETERS, without the @ at the ends. The variables
// must be known. Appends a warning for each number that cannot be read. Fails if a texture has an unknown default.
PResult<void> ReadMarker(PStringView Marker, PArray<PShaderParameter>& Parameters, PString& OutWarnings)
{
    // PE_PARAMETER, the kind, the name, the default, the range and an empty part.
    const PArray<PString> Parts = Split(Marker, '|');
    const bool bRange = Parts.Num() > 1 && Parts[1] == PString("Range");
    const int32 PartCount = bRange ? 7 : 5;
    const bool bTexture = Parts.Num() == PartCount && Parts[1] == PString("Texture");
    PShaderDefaultTexture DefaultTexture = PShaderDefaultTexture::White;
    if (bTexture && !ParseDefaultTexture(Parts[3], DefaultTexture))
    {
        return PError{PString::Format(
            "The default of the texture parameter '{}' must be White, Black or Normal, not '{}'", Parts[2], Parts[3])};
    }

    for (PShaderParameter& Parameter : Parameters)
    {
        // The markers also list the parameters of a group that the shader does not use.
        if (Parts.Num() < PartCount || !(Parameter.Variable.Name == Parts[2]))
        {
            continue;
        }
        if (bTexture)
        {
            Parameter.Kind = PShaderParameterKind::Texture;
            Parameter.DefaultTexture = DefaultTexture;
            Parameter.Default = {0.0};
            continue;
        }

        Parameter.Kind = bRange                         ? PShaderParameterKind::Range
                         : Parts[1] == PString("Color") ? PShaderParameterKind::Color
                                                        : PShaderParameterKind::Value;
        const int32 ComponentCount = Parameter.Variable.Rows * Parameter.Variable.Columns;
        bool bValid = Parts.Num() == PartCount;
        if (!bValid || !ParseDefault(Parts[3], ComponentCount, Parameter.Default))
        {
            bValid = false;
            Parameter.Default.Clear();
            Parameter.Default.SetNum(ComponentCount);
        }
        if (bRange && (!ParseNumber(Parts[Parts.Num() - 3], Parameter.Min) ||
                       !ParseNumber(Parts[Parts.Num() - 2], Parameter.Max)))
        {
            bValid = false;
        }
        if (!bValid)
        {
            OutWarnings += PString::Format(
                "The default or the range of the parameter '{}' is 0, because it is not a number or has the wrong "
                "number of components\n",
                Parameter.Variable.Name);
        }
    }
    return {};
}

PResult<void> ReadMarkers(PStringView Text, PArray<PShaderParameter>& Parameters, PString& OutWarnings)
{
    constexpr const char* Start = "@PE_PARAMETER|";
    for (int32 Index = 0; Index < Text.Length(); ++Index)
    {
        const PStringView Rest = Text.RightChop(Index);
        if (Rest[0] != '@' || !Rest.StartsWith(Start))
        {
            continue;
        }
        int32 Length = 1;
        while (Length < Rest.Length() && Rest[Length] != '@')
        {
            ++Length;
        }
        const PResult<void> Read = ReadMarker(PStringView(Rest.GetData() + 1, Length - 1), Parameters, OutWarnings);
        if (!Read.IsOk())
        {
            return Read;
        }
        Index += Length;
    }
    return {};
}

// Runs DXC. Fails with the errors, and OutWarnings has the warnings otherwise.
PResult<PComPtr<IDxcResult>> RunDxc(
    IDxcCompiler3& Compiler,
    PIncludeHandler& IncludeHandler,
    const PString& Source,
    const PArray<PString>& Arguments,
    PString& OutWarnings)
{
    PArray<PWideString> WideArguments;
    for (const PString& Argument : Arguments)
    {
        WideArguments.Emplace(Argument);
    }
    PArray<const wchar_t*> ArgumentPointers;
    for (const PWideString& Argument : WideArguments)
    {
        ArgumentPointers.Add(Argument.CStr());
    }

    const DxcBuffer Buffer = {Source.CStr(), static_cast<SIZE_T>(Source.Length()), DXC_CP_UTF8};
    PComPtr<IDxcResult> Result;
    PE_CHECK_HR(Compiler.Compile(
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
    OutWarnings = std::move(Text);
    return Result;
}

// Fills Parameters and ParameterSize of Shader. Runs DXC twice more, because the reflection of the real shader has
// neither the parameters nor their defaults.
PResult<void> FindParameters(
    IDxcUtils& Utils,
    IDxcCompiler3& Compiler,
    PIncludeHandler& IncludeHandler,
    const PString& Source,
    const PArray<PString>& Arguments,
    PCompiledShader& Shader)
{
    // The first run reported the same warnings.
    PString Warnings;
    PArray<PString> ReflectArguments = Arguments;
    ReflectArguments.Add("-D");
    ReflectArguments.Add("PE_REFLECT_PARAMETERS");
    const PResult<PComPtr<IDxcResult>> Reflected = RunDxc(Compiler, IncludeHandler, Source, ReflectArguments, Warnings);
    if (!Reflected.IsOk())
    {
        return PError{"While compiling to find the parameters:\n" + Reflected.GetError()};
    }
    uint32 Size = 0;
    PResult<PArray<PShaderParameter>> Parameters = ReadParameters(Utils, *Reflected.GetValue().Get(), Size);
    if (!Parameters.IsOk())
    {
        return PError{"While compiling to find the parameters:\n" + Parameters.GetError()};
    }

    PArray<PString> ListArguments = Arguments;
    ListArguments.Add("-D");
    ListArguments.Add("PE_LIST_PARAMETERS");
    ListArguments.Add("-P");
    const PResult<PComPtr<IDxcResult>> Listed = RunDxc(Compiler, IncludeHandler, Source, ListArguments, Warnings);
    if (!Listed.IsOk())
    {
        return PError{"While preprocessing to find the defaults of the parameters:\n" + Listed.GetError()};
    }
    PComPtr<IDxcBlobUtf8> Text;
    PE_CHECK_HR(Listed.GetValue()->GetOutput(DXC_OUT_HLSL, IID_PPV_ARGS(Text.GetAddressOf()), nullptr));
    const PResult<void> Read = ReadMarkers(
        PStringView(Text->GetStringPointer(), static_cast<int32>(Text->GetStringLength())),
        Parameters.GetValue(),
        Shader.Warnings);
    if (!Read.IsOk())
    {
        return Read;
    }

    // Members that were not declared with the macros, and arrays, have no marker. They stay 0.
    for (PShaderParameter& Parameter : Parameters.GetValue())
    {
        if (!Parameter.Default.IsEmpty())
        {
            Shader.Reflection.Parameters.Add(std::move(Parameter));
        }
    }
    Shader.Reflection.ParameterSize = Size;
    return {};
}

PResult<PCompiledShader> CompileSource(const PShaderCompileDesc& Desc, const PString& Source)
{
    // DXC objects must not be shared between threads, so each compilation has its own.
    PComPtr<IDxcUtils> Utils;
    PComPtr<IDxcCompiler3> Compiler;
    PE_CHECK_HR(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(Utils.GetAddressOf())));
    PE_CHECK_HR(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(Compiler.GetAddressOf())));

    const PArray<PString> Arguments = GetArguments(Desc);
    PIncludeHandler IncludeHandler(*Utils.Get(), Desc.VirtualPath, Source);
    PCompiledShader Shader;
    const PResult<PComPtr<IDxcResult>> Result = RunDxc(
        *Compiler.Get(), IncludeHandler, Source, Arguments, Shader.Warnings);
    if (!Result.IsOk())
    {
        return PError{Result.GetError()};
    }

    PResult<PShaderReflection> Reflection = ReadReflection(*Utils.Get(), *Result.GetValue().Get());
    if (!Reflection.IsOk())
    {
        return PError{Reflection.GetError()};
    }

    PComPtr<IDxcBlob> Object;
    PE_CHECK_HR(Result.GetValue()->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(Object.GetAddressOf()), nullptr));

    Shader.Bytecode.SetNum(static_cast<int32>(Object->GetBufferSize()));
    std::memcpy(Shader.Bytecode.GetData(), Object->GetBufferPointer(), Object->GetBufferSize());
    Shader.Dependencies.Add(MakeDependency(Desc.VirtualPath, Source));
    IncludeHandler.AppendDependencies(Shader.Dependencies);
    Shader.Reflection = std::move(Reflection.GetValue());

    if (HasDependency(Shader.Dependencies, ParameterFile))
    {
        const PResult<void> Found = FindParameters(
            *Utils.Get(), *Compiler.Get(), IncludeHandler, Source, Arguments, Shader);
        if (!Found.IsOk())
        {
            return PError{Found.GetError()};
        }
    }
    return Shader;
}
}

PString PShaderDefine::GetText(const PArray<PShaderDefine>& Defines)
{
    PString Text;
    for (const PShaderDefine& Define : Defines)
    {
        Text += PString::Format(" [{}={}]", Define.Name, Define.Value);
    }
    return Text;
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
    const PString Name = PString::Format(
        "{} ({}){}", Desc.VirtualPath, Desc.EntryPoint, PShaderDefine::GetText(Desc.Defines));
    if (!Shader.IsOk())
    {
        PE_LOG(LogShader, Error, "Failed to compile {}:\n{}", Name, Shader.GetError());
        return Shader;
    }

    const PString& Warnings = Shader.GetValue().Warnings;
    if (!Warnings.IsEmpty())
    {
        PE_LOG(LogShader, Warning, "Compiled {} with warnings:\n{}", Name, Warnings);
    }
    else
    {
        PE_LOG(LogShader, Verbose, "Compiled {}", Name);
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
