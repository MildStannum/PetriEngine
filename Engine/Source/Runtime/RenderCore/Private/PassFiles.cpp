#include "RenderCore/PassFiles.h"

#include "Core/Misc/Json.h"
#include "Core/Misc/Paths.h"
#include "Core/Misc/SimilarName.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/PlatformTime.h"
#include "RenderCore/RenderCoreLog.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraph.h"
#include "RenderCore/ShaderParameters.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

#include <bit>
#include <utility>

namespace
{
constexpr const char* FileExtension = ".ppass";
constexpr const char* IndexSuffix = "Index";
constexpr const char* WriteIndexSuffix = "WriteIndex";
constexpr const char* Keys[] = {
    "Type", "Shader", "EntryPoint", "Hook", "Order", "Read", "Write", "ReadWrite", "Parameters"};

struct PFilePassConstants
{
    uint32 Values[PDevice::DrawConstantCount] = {};
};

bool IsKnownKey(PStringView Key)
{
    for (const char* Known : Keys)
    {
        if (Key == Known)
        {
            return true;
        }
    }
    return false;
}

// These return the error, or an empty text. A missing key leaves the output as it is.
PString ParseText(const PJsonValue& Json, const char* Key, PString& OutText)
{
    if (!Json.Contains(Key))
    {
        return PString();
    }
    OutText = Json[Key].GetString();
    return OutText.IsEmpty() ? PString::Format("\"{}\" must be a text that is not empty", Key) : PString();
}

PString ParseInteger(const PJsonValue& Json, const char* Key, int32& OutValue)
{
    if (!Json.Contains(Key))
    {
        return PString();
    }
    const PJsonValue& Value = Json[Key];
    const int64 Integer = Value.GetInt();
    OutValue = static_cast<int32>(Integer);
    if (!Value.IsNumber() || static_cast<double>(Integer) != Value.GetNumber() || Integer != OutValue)
    {
        return PString::Format("\"{}\" must be an integer", Key);
    }
    return PString();
}

PString ParseNames(const PJsonValue& Json, const char* Key, PArray<PName>& OutNames)
{
    if (!Json.Contains(Key))
    {
        return PString();
    }
    const PJsonValue& Values = Json[Key];
    for (int32 Index = 0; Values.IsArray() && Index < Values.Num(); ++Index)
    {
        const PName Name(Values[Index].GetString());
        if (OutNames.Contains(Name) && !Name.IsNone())
        {
            return PString::Format("\"{}\" has '{}' twice", Key, Name);
        }
        OutNames.Add(Name);
    }
    if (!Values.IsArray() || OutNames.Contains(PName()))
    {
        return PString::Format("\"{}\" must be an array of texture names", Key);
    }
    return PString();
}

int32 GetGroupCount(int32 Size, int32 GroupSize)
{
    return (Size + GroupSize - 1) / GroupSize;
}
}

PPassFiles::PPassFiles(
    PShaderLibrary& InShaderLibrary, PShaderParameters& InParameters, PRenderExtensions& InExtensions)
    : ShaderLibrary(InShaderLibrary),
      Parameters(InParameters),
      Extensions(InExtensions),
      Directory(PPaths::GetProjectShaderDir()),
      Watcher(Directory)
{
    ReadFiles();
}

PPassFiles::~PPassFiles()
{
    ReleaseShaders();
}

bool PPassFiles::Tick(double TimeSeconds, double DeltaSeconds)
{
    Time = static_cast<float>(TimeSeconds);
    DeltaTime = static_cast<float>(DeltaSeconds);
    FrameIndex = bFirstFrame ? 0 : FrameIndex + 1;
    bFirstFrame = false;

    if (CollectChanges())
    {
        bChanged = true;
        LastChangeSeconds = PPlatformTime::GetSeconds();
    }
    const bool bRead = bChanged && PPlatformTime::GetSeconds() - LastChangeSeconds >= SettleSeconds;
    if (bRead)
    {
        bChanged = false;
        ReadFiles();
        PE_LOG(LogRenderGraph, Info, "Read the pass files again ({})", Files.Num());
    }

    for (const PUniquePtr<PFilePass>& Pass : Passes)
    {
        UpdateBindings(*Pass);
    }
    return bRead;
}

const PArray<PPassFileInfo>& PPassFiles::GetFiles() const
{
    return Files;
}

bool PPassFiles::CollectChanges()
{
    PArray<PPath> Paths;
    bool bFound = !Watcher.Poll(Paths);
    for (const PPath& Path : Paths)
    {
        bFound |= PStringView(Path.GetExtension()).EqualsIgnoreCase(FileExtension);
    }
    return bFound;
}

void PPassFiles::ReadFiles()
{
    Files.Clear();
    PArray<PUniquePtr<PFilePass>> NewPasses;
    PArray<PRenderExtensions::PFileHook> Hooks;
    for (const PPath& Path : PFileSystem::FindFiles(Directory, FileExtension))
    {
        PPassFileInfo Info;
        const PString FullPath = Path.ToString();
        Info.Name = PName(PStringView(Path.GetStem()));
        Info.Path = PString(PStringView(FullPath).RightChop(Directory.ToString().Length() + 1));

        PShaderDesc Shader;
        PUniquePtr<PFilePass> Pass = PUniquePtr<PFilePass>::Make();
        Info.Error = ParseFile(Path, Info, Shader, *Pass);
        if (!Info.Error.IsEmpty())
        {
            PE_LOG(LogRenderGraph, Error, "Pass file {}: {}", Info.Path, Info.Error);
            Files.Add(std::move(Info));
            continue;
        }

        Pass->Shader = ShaderLibrary.Load(Shader);
        Pass->FileIndex = Files.Num();
        const PFilePass& Added = *Pass;
        const auto Function = [this, &Added](PRenderGraph& Graph)
        {
            AddPass(Graph, Added);
        };
        Hooks.Add({Info.Hook, Function, Info.Order});
        Files.Add(std::move(Info));
        NewPasses.Add(std::move(Pass));
    }

    SetParameters(NewPasses);

    // The old hooks point to the old passes, so replace them first.
    Extensions.SetFileHooks(Hooks);
    // After the new passes loaded their shaders, so that the shaders that stay are not compiled again.
    ReleaseShaders();
    Passes = std::move(NewPasses);
}

void PPassFiles::SetParameters(const PArray<PUniquePtr<PFilePass>>& NewPasses)
{
    // Passes may share a shader. Returns false if none of them uses it.
    const auto FindValues =
        [](const PArray<PUniquePtr<PFilePass>>& From, PShaderHandle Shader, PArray<PParameterValue>& OutValues)
    {
        bool bFound = false;
        for (const PUniquePtr<PFilePass>& Pass : From)
        {
            if (Pass->Shader == Shader)
            {
                bFound = true;
                OutValues.Append(Pass->ParameterValues);
            }
        }
        return bFound;
    };

    PArray<PShaderHandle> Finished;
    for (const PUniquePtr<PFilePass>& Pass : NewPasses)
    {
        if (Finished.Contains(Pass->Shader))
        {
            continue;
        }
        Finished.Add(Pass->Shader);

        PArray<PParameterValue> OldValues;
        PArray<PParameterValue> NewValues;
        const bool bWasUsed = FindValues(Passes, Pass->Shader, OldValues);
        FindValues(NewPasses, Pass->Shader, NewValues);
        if (bWasUsed && OldValues == NewValues)
        {
            continue;
        }
        Parameters.ClearValues(Pass->Shader);
        for (const PParameterValue& Value : NewValues)
        {
            Parameters.SetValue(Pass->Shader, Value.Name, Value.Components.GetData(), Value.Components.Num());
        }
    }
}

void PPassFiles::ReleaseShaders()
{
    for (const PUniquePtr<PFilePass>& Pass : Passes)
    {
        ShaderLibrary.Release(Pass->Shader);
    }
}

PString PPassFiles::ParseFile(const PPath& Path, PPassFileInfo& OutInfo, PShaderDesc& OutShader, PFilePass& OutPass)
{
    const PResult<PString> Text = PFileSystem::ReadText(Path);
    if (!Text.IsOk())
    {
        return Text.GetError();
    }
    const PResult<PJsonValue> Parsed = PJson::Parse(Text.GetValue());
    if (!Parsed.IsOk())
    {
        return Parsed.GetError();
    }
    const PJsonValue& Json = Parsed.GetValue();
    if (!Json.IsObject())
    {
        return "The file must hold a JSON object";
    }
    for (const PJsonMember& Member : Json.GetMembers())
    {
        if (!IsKnownKey(Member.Key))
        {
            return PString::Format("Unknown key \"{}\"", Member.Key);
        }
    }
    for (const char* Key : {"Type", "Shader", "Hook"})
    {
        if (!Json.Contains(Key))
        {
            return PString::Format("\"{}\" is missing", Key);
        }
    }

    const PString Type = Json["Type"].GetString();
    const bool bCompute = Type == "Compute";
    if (!bCompute && !(Type == "Fullscreen"))
    {
        return "\"Type\" must be \"Fullscreen\" or \"Compute\"";
    }
    OutInfo.Type = bCompute ? PRenderGraphPassType::Compute : PRenderGraphPassType::Fullscreen;
    OutShader.Stage = bCompute ? PShaderStage::Compute : PShaderStage::Pixel;
    OutShader.EntryPoint = bCompute ? "ComputeMain" : "PixelMain";

    PString Hook;
    const PString Errors[] = {
        ParseText(Json, "Shader", OutShader.VirtualPath),
        ParseText(Json, "EntryPoint", OutShader.EntryPoint),
        ParseText(Json, "Hook", Hook),
        ParseInteger(Json, "Order", OutInfo.Order),
        ParseParameters(Json, OutPass),
    };
    for (const PString& Error : Errors)
    {
        if (!Error.IsEmpty())
        {
            return Error;
        }
    }
    OutInfo.Hook = PName(PStringView(Hook));
    return ParseTextures(Json, OutInfo, OutPass);
}

PString PPassFiles::ParseParameters(const PJsonValue& Json, PFilePass& OutPass)
{
    if (!Json.Contains("Parameters"))
    {
        return PString();
    }
    const PJsonValue& Values = Json["Parameters"];
    if (!Values.IsObject())
    {
        return "\"Parameters\" must be an object";
    }
    for (const PJsonMember& Member : Values.GetMembers())
    {
        PParameterValue& Value = OutPass.ParameterValues.Emplace();
        Value.Name = Member.Key;
        if (Member.Value.IsBool())
        {
            Value.Components.Add(Member.Value.GetBool() ? 1.0 : 0.0);
        }
        else if (Member.Value.IsNumber())
        {
            Value.Components.Add(Member.Value.GetNumber());
        }

        bool bNumbers = true;
        for (int32 Index = 0; Member.Value.IsArray() && Index < Member.Value.Num(); ++Index)
        {
            bNumbers &= Member.Value[Index].IsNumber();
            Value.Components.Add(Member.Value[Index].GetNumber());
        }
        constexpr int32 MaxCount = PShaderParameters::MaxComponentCount;
        if (!bNumbers || Value.Components.IsEmpty() || Value.Components.Num() > MaxCount)
        {
            return PString::Format(
                "The parameter \"{}\" must be a number, true, false, or an array of up to {} numbers",
                Member.Key,
                MaxCount);
        }
    }
    return PString();
}

PString PPassFiles::ParseTextures(const PJsonValue& Json, const PPassFileInfo& Info, PFilePass& OutPass)
{
    const PString Errors[] = {
        ParseNames(Json, "Read", OutPass.Reads),
        ParseNames(Json, "Write", OutPass.Writes),
        ParseNames(Json, "ReadWrite", OutPass.ReadWrites),
    };
    for (const PString& Error : Errors)
    {
        if (!Error.IsEmpty())
        {
            return Error;
        }
    }

    if (Info.Type == PRenderGraphPassType::Fullscreen)
    {
        constexpr int32 MaxCount = PGraphicsPipelineDesc::MaxColorTargets;
        if (OutPass.Writes.IsEmpty() || OutPass.Writes.Num() > MaxCount || !OutPass.ReadWrites.IsEmpty())
        {
            return PString::Format(
                "A fullscreen pass needs 1 to {} textures in \"Write\" and none in \"ReadWrite\"", MaxCount);
        }
    }
    else if (OutPass.Writes.IsEmpty() && OutPass.ReadWrites.IsEmpty())
    {
        return "A compute pass needs a texture in \"Write\" or \"ReadWrite\"";
    }
    for (const PName Name : OutPass.ReadWrites)
    {
        if (OutPass.Reads.Contains(Name) || OutPass.Writes.Contains(Name))
        {
            return PString::Format("'{}' is in \"ReadWrite\", so it cannot be in \"Read\" or \"Write\"", Name);
        }
    }
    return PString();
}

PString
PPassFiles::GetMissingValueError(PStringView Variable, const PArray<PString>& ValueNames, const PFilePass& Pass) const
{
    const bool bCompute = Files[Pass.FileIndex].Type == PRenderGraphPassType::Compute;
    const bool bWrite = Variable.EndsWith(WriteIndexSuffix);
    if (!Variable.EndsWith(IndexSuffix) || (bWrite && !bCompute))
    {
        return PString::Format(
            "There is no value for the shader variable '{}'{}", Variable, PSimilarName::GetHint(Variable, ValueNames));
    }

    // Either the shader or the file may be wrong, so name both.
    const PStringView Texture = Variable.LeftChop(PStringView(bWrite ? WriteIndexSuffix : IndexSuffix).Length());
    PArray<PString> Names;
    for (const PName Name : bWrite ? Pass.Writes : Pass.Reads)
    {
        Names.Add(Name.ToString());
    }
    for (const PName Name : Pass.ReadWrites)
    {
        if (!bWrite)
        {
            Names.Add(Name.ToString());
        }
    }
    const PString Similar = PSimilarName::Find(Texture, Names);
    return PString::Format(
        "The shader variable '{}' needs '{}' in {}{}",
        Variable,
        Texture,
        bWrite ? "\"Write\"" : "\"Read\" or \"ReadWrite\"",
        Similar.IsEmpty() ? PString() : PString::Format(". The file has '{}'", Similar));
}

PString PPassFiles::FindBindings(const PShaderReflection& Reflection, PFilePass& Pass) const
{
    Pass.Bindings.Clear();
    if (Files[Pass.FileIndex].Type == PRenderGraphPassType::Compute)
    {
        Pass.GroupSizeX = static_cast<int32>(Reflection.ThreadGroupSize[0]);
        Pass.GroupSizeY = static_cast<int32>(Reflection.ThreadGroupSize[1]);
    }

    const PArray<PValue> Values = GetValues(Pass);
    PArray<PString> ValueNames;
    for (const PValue& Value : Values)
    {
        ValueNames.Add(Value.VariableName);
    }

    for (const PShaderConstantBuffer& Buffer : Reflection.ConstantBuffers)
    {
        constexpr uint32 MaxSize = PDevice::DrawConstantCount * sizeof(uint32);
        // The graph binds the frame constants and the view constants.
        if (Buffer.Register == 1 || Buffer.Register == 2)
        {
            continue;
        }
        if (Buffer.Register != 0)
        {
            return PString::Format(
                "The shader uses the constant buffer '{}' in b{}, but only b0, b1 and b2 are set",
                Buffer.Name,
                Buffer.Register);
        }
        if (Buffer.Size > MaxSize)
        {
            return PString::Format(
                "The constant buffer '{}' has {} bytes, but at most {} fit", Buffer.Name, Buffer.Size, MaxSize);
        }

        for (const PShaderVariable& Variable : Buffer.Variables)
        {
            const int32 ValueIndex = ValueNames.IndexOf(Variable.Name);
            if (ValueIndex == IndexNone)
            {
                return GetMissingValueError(Variable.Name, ValueNames, Pass);
            }

            const PValue& Value = Values[ValueIndex];
            const bool bFloat = Value.Type == PValueType::Time || Value.Type == PValueType::DeltaTime;
            const PShaderBaseType BaseType = bFloat ? PShaderBaseType::Float : PShaderBaseType::Uint;
            if (Variable.BaseType != BaseType || Variable.Rows != 1 || Variable.Columns != 1 ||
                Variable.ArrayCount != 0)
            {
                return PString::Format(
                    "The shader variable '{}' must be a {}", Variable.Name, bFloat ? "float" : "uint");
            }
            Pass.Bindings.Add({Value.Type, Value.Texture, static_cast<int32>(Variable.Offset / sizeof(uint32))});
        }
    }
    return PString();
}

void PPassFiles::UpdateBindings(PFilePass& Pass)
{
    const PShader& Shader = ShaderLibrary.GetShader(Pass.Shader);
    if (Pass.ShaderVersion == Shader.GetVersion())
    {
        return;
    }
    Pass.ShaderVersion = Shader.GetVersion();

    PPassFileInfo& Info = Files[Pass.FileIndex];
    Info.Error = FindBindings(Shader.GetReflection(), Pass);
    if (!Info.Error.IsEmpty())
    {
        PE_LOG(LogRenderGraph, Error, "Pass file {}: {}", Info.Path, Info.Error);
    }
}

PArray<PPassFiles::PValue> PPassFiles::GetValues(const PFilePass& Pass) const
{
    PArray<PValue> Values = {
        {"Time", PValueType::Time, PName()},
        {"DeltaTime", PValueType::DeltaTime, PName()},
        {"FrameIndex", PValueType::FrameIndex, PName()},
        {"ParameterIndex", PValueType::ParameterIndex, PName()},
    };
    for (const PName Name : Pass.Reads)
    {
        Values.Add({Name.ToString() + IndexSuffix, PValueType::TextureIndex, Name});
    }
    for (const PName Name : Pass.ReadWrites)
    {
        Values.Add({Name.ToString() + IndexSuffix, PValueType::TextureIndex, Name});
    }
    if (Files[Pass.FileIndex].Type == PRenderGraphPassType::Compute)
    {
        for (const PName Name : Pass.Writes)
        {
            Values.Add({Name.ToString() + WriteIndexSuffix, PValueType::TextureWriteIndex, Name});
        }
    }
    return Values;
}

void PPassFiles::AddPass(PRenderGraph& Graph, const PFilePass& Pass) const
{
    const PPassFileInfo& Info = Files[Pass.FileIndex];
    if (!Info.Error.IsEmpty())
    {
        return;
    }

    PRenderGraphPass& Added = Info.Type == PRenderGraphPassType::Compute
                                  ? Graph.AddComputePass(Info.Name, Pass.Shader)
                                  : Graph.AddFullscreenPass(Info.Name, Pass.Shader);
    for (const PName Name : Pass.Reads)
    {
        Added.Read(Name);
    }
    for (const PName Name : Pass.Writes)
    {
        Added.Write(Name);
    }
    for (const PName Name : Pass.ReadWrites)
    {
        Added.ReadWrite(Name);
    }
    Added.Execute(
        [this, &Pass](PRenderGraphContext& Context)
        {
            RunPass(Context, Pass);
        });
}

void PPassFiles::RunPass(PRenderGraphContext& Context, const PFilePass& Pass) const
{
    PFilePassConstants Constants;
    for (const PBinding& Binding : Pass.Bindings)
    {
        uint32& Value = Constants.Values[Binding.ConstantIndex];
        switch (Binding.Type)
        {
            case PValueType::TextureIndex:
                Value = Context.GetIndex(Binding.Texture);
                break;
            case PValueType::TextureWriteIndex:
                Value = Context.GetWriteIndex(Binding.Texture);
                break;
            case PValueType::Time:
                Value = std::bit_cast<uint32>(Time);
                break;
            case PValueType::DeltaTime:
                Value = std::bit_cast<uint32>(DeltaTime);
                break;
            case PValueType::FrameIndex:
                Value = FrameIndex;
                break;
            case PValueType::ParameterIndex:
                Value = Parameters.GetIndex(Pass.Shader, Context.GetCommandList());
                break;
        }
    }

    PCommandList& List = Context.GetCommandList();
    if (!Pass.Bindings.IsEmpty())
    {
        List.SetDrawConstants(Constants);
    }
    if (Files[Pass.FileIndex].Type == PRenderGraphPassType::Compute)
    {
        const PName Target = Pass.ReadWrites.IsEmpty() ? Pass.Writes[0] : Pass.ReadWrites[0];
        const PGraphTextureDesc& Desc = Context.GetDesc(Target);
        List.Dispatch(GetGroupCount(Desc.Width, Pass.GroupSizeX), GetGroupCount(Desc.Height, Pass.GroupSizeY));
    }
}
