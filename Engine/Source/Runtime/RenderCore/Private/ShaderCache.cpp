#include "ShaderCache.h"

#include "Core/Misc/Hash.h"
#include "Core/Platform/FileSystem.h"
#include "RenderCore/RenderCoreLog.h"

#include <cstring>
#include <utility>

namespace
{
struct PCacheHeader
{
    char Magic[4] = {'P', 'S', 'H', 'C'};
    uint32 Version = PShaderCache::FormatVersion;

    // Of everything after the header.
    uint64 Hash = 0;
};
static_assert(sizeof(PCacheHeader) == 16);

class PCacheWriter
{
public:
    void Write(const void* Data, int32 Size)
    {
        const int32 Offset = Bytes.Num();
        Bytes.SetNum(Offset + Size);
        std::memcpy(Bytes.GetData() + Offset, Data, static_cast<size_t>(Size));
    }

    template <typename T>
    void WriteValue(T Value)
    {
        Write(&Value, sizeof(Value));
    }

    void WriteText(PStringView Text)
    {
        WriteValue(static_cast<uint32>(Text.Length()));
        Write(Text.GetData(), Text.Length());
    }

    PArray<uint8> Bytes;
};

// Every function returns false at the end of the data.
class PCacheReader
{
public:
    PCacheReader(const uint8* InData, int32 InSize) : Data(InData), Size(InSize)
    {
    }

    template <typename T>
    bool ReadValue(T& OutValue)
    {
        if (Size < static_cast<int32>(sizeof(T)))
        {
            return false;
        }
        std::memcpy(&OutValue, Data, sizeof(T));
        Skip(sizeof(T));
        return true;
    }

    bool ReadText(PString& OutText)
    {
        uint32 Length = 0;
        if (!ReadValue(Length) || Length > static_cast<uint32>(Size))
        {
            return false;
        }
        OutText = PString(PStringView(reinterpret_cast<const char*>(Data), static_cast<int32>(Length)));
        Skip(static_cast<int32>(Length));
        return true;
    }

    bool ReadBytes(PArray<uint8>& OutBytes)
    {
        uint32 Count = 0;
        if (!ReadValue(Count) || Count > static_cast<uint32>(Size))
        {
            return false;
        }
        OutBytes.SetNum(static_cast<int32>(Count));
        std::memcpy(OutBytes.GetData(), Data, Count);
        Skip(static_cast<int32>(Count));
        return true;
    }

private:
    void Skip(int32 Count)
    {
        Data += Count;
        Size -= Count;
    }

    const uint8* Data;
    int32 Size;
};

bool ReadDependencies(PCacheReader& Reader, PArray<PShaderDependency>& OutDependencies)
{
    uint32 Count = 0;
    if (!Reader.ReadValue(Count))
    {
        return false;
    }
    for (uint32 Index = 0; Index < Count; ++Index)
    {
        PShaderDependency Dependency;
        if (!Reader.ReadText(Dependency.VirtualPath) || !Reader.ReadValue(Dependency.Size) ||
            !Reader.ReadValue(Dependency.Hash))
        {
            return false;
        }
        OutDependencies.Add(std::move(Dependency));
    }
    return true;
}

bool ReadVariable(PCacheReader& Reader, PShaderVariable& OutVariable)
{
    return Reader.ReadText(OutVariable.Name) && Reader.ReadText(OutVariable.TypeName) &&
           Reader.ReadValue(OutVariable.BaseType) && Reader.ReadValue(OutVariable.Rows) &&
           Reader.ReadValue(OutVariable.Columns) && Reader.ReadValue(OutVariable.ArrayCount) &&
           Reader.ReadValue(OutVariable.Offset) && Reader.ReadValue(OutVariable.Size);
}

bool ReadParameters(PCacheReader& Reader, PShaderReflection& OutReflection)
{
    uint32 Count = 0;
    if (!Reader.ReadValue(OutReflection.ParameterSize) || !Reader.ReadValue(Count))
    {
        return false;
    }
    for (uint32 Index = 0; Index < Count; ++Index)
    {
        PShaderParameter Parameter;
        uint32 ComponentCount = 0;
        if (!ReadVariable(Reader, Parameter.Variable) || !Reader.ReadValue(Parameter.Kind) ||
            !Reader.ReadValue(Parameter.Min) || !Reader.ReadValue(Parameter.Max) || !Reader.ReadValue(ComponentCount))
        {
            return false;
        }
        for (uint32 Component = 0; Component < ComponentCount; ++Component)
        {
            double Value = 0.0;
            if (!Reader.ReadValue(Value))
            {
                return false;
            }
            Parameter.Default.Add(Value);
        }
        OutReflection.Parameters.Add(std::move(Parameter));
    }
    return true;
}

bool ReadReflection(PCacheReader& Reader, PShaderReflection& OutReflection)
{
    uint32 BufferCount = 0;
    if (!Reader.ReadValue(BufferCount))
    {
        return false;
    }
    for (uint32 BufferIndex = 0; BufferIndex < BufferCount; ++BufferIndex)
    {
        PShaderConstantBuffer Buffer;
        uint32 VariableCount = 0;
        if (!Reader.ReadText(Buffer.Name) || !Reader.ReadValue(Buffer.Register) || !Reader.ReadValue(Buffer.Size) ||
            !Reader.ReadValue(VariableCount))
        {
            return false;
        }
        for (uint32 VariableIndex = 0; VariableIndex < VariableCount; ++VariableIndex)
        {
            PShaderVariable Variable;
            if (!ReadVariable(Reader, Variable))
            {
                return false;
            }
            Buffer.Variables.Add(std::move(Variable));
        }
        OutReflection.ConstantBuffers.Add(std::move(Buffer));
    }
    return Reader.ReadValue(OutReflection.ThreadGroupSize) && ReadParameters(Reader, OutReflection);
}

void WriteVariable(PCacheWriter& Writer, const PShaderVariable& Variable)
{
    Writer.WriteText(Variable.Name);
    Writer.WriteText(Variable.TypeName);
    Writer.WriteValue(Variable.BaseType);
    Writer.WriteValue(Variable.Rows);
    Writer.WriteValue(Variable.Columns);
    Writer.WriteValue(Variable.ArrayCount);
    Writer.WriteValue(Variable.Offset);
    Writer.WriteValue(Variable.Size);
}

void WriteReflection(PCacheWriter& Writer, const PShaderReflection& Reflection)
{
    Writer.WriteValue(static_cast<uint32>(Reflection.ConstantBuffers.Num()));
    for (const PShaderConstantBuffer& Buffer : Reflection.ConstantBuffers)
    {
        Writer.WriteText(Buffer.Name);
        Writer.WriteValue(Buffer.Register);
        Writer.WriteValue(Buffer.Size);
        Writer.WriteValue(static_cast<uint32>(Buffer.Variables.Num()));
        for (const PShaderVariable& Variable : Buffer.Variables)
        {
            WriteVariable(Writer, Variable);
        }
    }
    Writer.Write(Reflection.ThreadGroupSize, sizeof(Reflection.ThreadGroupSize));

    Writer.WriteValue(Reflection.ParameterSize);
    Writer.WriteValue(static_cast<uint32>(Reflection.Parameters.Num()));
    for (const PShaderParameter& Parameter : Reflection.Parameters)
    {
        WriteVariable(Writer, Parameter.Variable);
        Writer.WriteValue(Parameter.Kind);
        Writer.WriteValue(Parameter.Min);
        Writer.WriteValue(Parameter.Max);
        Writer.WriteValue(static_cast<uint32>(Parameter.Default.Num()));
        for (const double Value : Parameter.Default)
        {
            Writer.WriteValue(Value);
        }
    }
}

bool IsUnchanged(const PShaderDependency& Dependency)
{
    const PResult<PShaderDependency> Current = PShaderCompiler::ReadDependency(Dependency.VirtualPath);
    return Current.IsOk() && Current.GetValue().Size == Dependency.Size && Current.GetValue().Hash == Dependency.Hash;
}

PError ReportDamage(const PPath& File)
{
    PError Error{PString::Format("The shader cache file is damaged: {}", File)};
    PE_LOG(LogShader, Warning, "{}", Error.Message);
    return Error;
}
}

PShaderCache::PShaderCache(const PPath& InDirectory) : Directory(InDirectory)
{
}

PResult<PCachedShader> PShaderCache::Find(PStringView CacheKey) const
{
    const PPath File = GetFile(CacheKey);
    const PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(File);
    if (!Bytes.IsOk())
    {
        return PError{};
    }

    const PCacheHeader Expected;
    PCacheHeader Header;
    const int32 BodySize = Bytes.GetValue().Num() - static_cast<int32>(sizeof(Header));
    if (BodySize < 0)
    {
        return ReportDamage(File);
    }
    std::memcpy(&Header, Bytes.GetValue().GetData(), sizeof(Header));
    if (std::memcmp(Header.Magic, Expected.Magic, sizeof(Header.Magic)) != 0 || Header.Version != Expected.Version)
    {
        return PError{};
    }

    const uint8* Body = Bytes.GetValue().GetData() + sizeof(Header);
    if (Header.Hash != PHash::HashBytes(Body, static_cast<uint64>(BodySize)))
    {
        return ReportDamage(File);
    }

    PCacheReader Reader(Body, BodySize);
    PString FileKey;
    PCachedShader Shader;
    if (!Reader.ReadText(FileKey) || !ReadDependencies(Reader, Shader.Dependencies) ||
        !Reader.ReadText(Shader.Warnings) || !ReadReflection(Reader, Shader.Reflection) ||
        !Reader.ReadBytes(Shader.Bytecode))
    {
        return ReportDamage(File);
    }

    if (!(PStringView(FileKey) == CacheKey))
    {
        return PError{};
    }
    for (const PShaderDependency& Dependency : Shader.Dependencies)
    {
        if (!IsUnchanged(Dependency))
        {
            return PError{};
        }
    }
    return Shader;
}

void PShaderCache::Store(PStringView CacheKey, const PCompiledShader& Shader) const
{
    PCacheWriter Body;
    Body.WriteText(CacheKey);
    Body.WriteValue(static_cast<uint32>(Shader.Dependencies.Num()));
    for (const PShaderDependency& Dependency : Shader.Dependencies)
    {
        Body.WriteText(Dependency.VirtualPath);
        Body.WriteValue(Dependency.Size);
        Body.WriteValue(Dependency.Hash);
    }
    Body.WriteText(Shader.Warnings);
    WriteReflection(Body, Shader.Reflection);
    Body.WriteValue(static_cast<uint32>(Shader.Bytecode.Num()));
    Body.Write(Shader.Bytecode.GetData(), Shader.Bytecode.Num());

    PCacheHeader Header;
    Header.Hash = PHash::HashBytes(Body.Bytes.GetData(), static_cast<uint64>(Body.Bytes.Num()));
    PCacheWriter File;
    File.WriteValue(Header);
    File.Write(Body.Bytes.GetData(), Body.Bytes.Num());

    const PResult<void> Written = PFileSystem::WriteBytesAtomic(
        GetFile(CacheKey), File.Bytes.GetData(), static_cast<uint64>(File.Bytes.Num()));
    if (!Written.IsOk())
    {
        PE_LOG(LogShader, Warning, "{}", Written.GetError());
    }
}

PPath PShaderCache::GetFile(PStringView CacheKey) const
{
    const uint64 Hash = PHash::HashBytes(CacheKey.GetData(), static_cast<uint64>(CacheKey.Length()));
    return Directory / PPath(PString::Format("{:016x}.pshader", Hash));
}
