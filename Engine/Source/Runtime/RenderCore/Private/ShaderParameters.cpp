#include "RenderCore/ShaderParameters.h"

#include "Core/Assert.h"
#include "RenderCore/RenderCoreLog.h"
#include "RenderCore/ShaderParameterValues.h"
#include "RHI/Device.h"

#include <cstring>
#include <utility>

namespace
{
// The value can move from one to the other. Textures always have their default.
bool IsSameParameter(const PShaderParameter& A, const PShaderParameter& B)
{
    return A.Kind != PShaderParameterKind::Texture && B.Kind != PShaderParameterKind::Texture &&
           A.Variable.BaseType == B.Variable.BaseType && A.Variable.Rows == B.Variable.Rows &&
           A.Variable.Columns == B.Variable.Columns && A.Variable.Size == B.Variable.Size && A.Default == B.Default;
}
}

PShaderParameters::PShaderParameters(PDevice& InDevice, const PShaderLibrary& InShaderLibrary)
    : Device(InDevice),
      ShaderLibrary(InShaderLibrary)
{
}

PShaderParameters::~PShaderParameters()
{
    for (const PUniquePtr<PShaderState>& State : States)
    {
        if (State && State->Buffer.IsValid())
        {
            Device.DestroyBuffer(State->Buffer);
        }
    }
}

void PShaderParameters::SetDefaultTextures(const uint32* Indices, int32 Count)
{
    PE_ASSERT(Count == DefaultTextureCount);
    std::memcpy(DefaultTextures, Indices, sizeof(DefaultTextures));
}

uint32 PShaderParameters::GetIndex(PShaderHandle Shader, PCommandList& CommandList)
{
    PShaderState& State = GetState(Shader);
    if (State.Values.IsEmpty())
    {
        return PDevice::InvalidDescriptorIndex;
    }

    if (State.bChanged)
    {
        const PShaderDesc& Desc = ShaderLibrary.GetShader(Shader).GetDesc();
        const PString Name = PString::Format("Parameters of {} ({})", Desc.VirtualPath, Desc.EntryPoint);
        PShaderParameterValues::Upload(Device, CommandList, State.Values, Name, State.Buffer);
        State.bChanged = false;
    }
    return Device.GetBuffer(State.Buffer).GetConstantBufferIndex();
}

void PShaderParameters::SetValue(PShaderHandle Shader, PStringView Name, const double* Components, int32 Count)
{
    PE_ASSERT(Count > 0 && Count <= MaxComponentCount);
    PShaderState& State = GetState(Shader);

    PSetValue* Value = nullptr;
    for (PSetValue& Other : State.SetValues)
    {
        if (PStringView(Other.Name) == Name)
        {
            Value = &Other;
        }
    }
    if (!Value)
    {
        Value = &State.SetValues.Emplace();
        Value->Name = PString(Name);
    }
    Value->Components.Clear();
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Value->Components.Add(Components[Index]);
    }

    // This value wins over the one from before the shader stopped using its parameters.
    for (int32 Index = State.KeptParameters.Num() - 1; Index >= 0; --Index)
    {
        if (State.KeptParameters[Index].Variable.Name == Value->Name)
        {
            State.KeptParameters.RemoveAt(Index);
        }
    }

    // The parameters are not known before the first compile.
    if (State.Version == 0)
    {
        return;
    }
    const PShaderParameter* Parameter = PShaderParameterValues::Find(State.Parameters, Value->Name);
    if (Parameter && PShaderParameterValues::IsMatch(*Parameter, Value->Components))
    {
        PShaderParameterValues::Write(State.Values, Parameter->Variable, Value->Components);
        State.bChanged = true;
    }
    CheckSetValue(State, ShaderLibrary.GetShader(Shader), *Value);
}

void PShaderParameters::SetValue(PShaderHandle Shader, PStringView Name, double Value)
{
    SetValue(Shader, Name, &Value, 1);
}

void PShaderParameters::ClearValues(PShaderHandle Shader)
{
    PShaderState& State = GetState(Shader);
    State.SetValues.Clear();
    State.ReportedNames.Clear();
    ResetValues(Shader);
}

void PShaderParameters::ResetValues(PShaderHandle Shader)
{
    PShaderState& State = GetState(Shader);
    State.KeptParameters.Clear();
    State.KeptValues.Clear();
    for (const PShaderParameter& Parameter : State.Parameters)
    {
        ResetValue(State, Parameter);
    }
    State.bChanged = true;
}

const PArray<PShaderParameter>& PShaderParameters::GetParameters(PShaderHandle Shader)
{
    return GetState(Shader).Parameters;
}

uint8* PShaderParameters::GetValues(PShaderHandle Shader)
{
    return GetState(Shader).Values.GetData();
}

void PShaderParameters::MarkChanged(PShaderHandle Shader)
{
    GetState(Shader).bChanged = true;
}

PShaderParameters::PShaderState& PShaderParameters::GetState(PShaderHandle Handle)
{
    const int32 Index = static_cast<int32>(Handle.Index);
    if (Index >= States.Num())
    {
        States.SetNum(Index + 1);
    }
    if (!States[Index])
    {
        States[Index] = PUniquePtr<PShaderState>::Make();
    }

    PShaderState& State = *States[Index];
    const PShader& Shader = ShaderLibrary.GetShader(Handle);
    if (State.Version != Shader.GetVersion())
    {
        UpdateLayout(State, Shader);
    }
    return State;
}

void PShaderParameters::UpdateLayout(PShaderState& State, const PShader& Shader)
{
    const PShaderReflection& Reflection = Shader.GetReflection();
    // Commenting out the code that uses the parameters must not lose their values.
    if (!State.Parameters.IsEmpty())
    {
        State.KeptParameters = std::move(State.Parameters);
        State.KeptValues = std::move(State.Values);
    }
    State.Parameters = Reflection.Parameters;
    State.Values.Clear();
    State.Version = Shader.GetVersion();
    State.Values.SetNum(static_cast<int32>(Reflection.ParameterSize));
    State.bChanged = true;

    for (const PShaderParameter& Parameter : State.Parameters)
    {
        const PShaderParameter* Old = PShaderParameterValues::Find(State.KeptParameters, Parameter.Variable.Name);
        if (Old && IsSameParameter(*Old, Parameter))
        {
            std::memcpy(
                State.Values.GetData() + Parameter.Variable.Offset,
                State.KeptValues.GetData() + Old->Variable.Offset,
                Parameter.Variable.Size);
        }
        else
        {
            ResetValue(State, Parameter);
        }
    }
    if (!State.Parameters.IsEmpty())
    {
        State.KeptParameters.Clear();
        State.KeptValues.Clear();
    }
    for (const PSetValue& Value : State.SetValues)
    {
        CheckSetValue(State, Shader, Value);
    }
}

void PShaderParameters::ResetValue(PShaderState& State, const PShaderParameter& Parameter)
{
    if (Parameter.Kind == PShaderParameterKind::Texture)
    {
        const uint32 TextureIndex = DefaultTextures[static_cast<int32>(Parameter.DefaultTexture)];
        PShaderParameterValues::WriteTexture(State.Values, Parameter.Variable, TextureIndex);
        return;
    }
    for (const PSetValue& Value : State.SetValues)
    {
        if (Value.Name == Parameter.Variable.Name && PShaderParameterValues::IsMatch(Parameter, Value.Components))
        {
            PShaderParameterValues::Write(State.Values, Parameter.Variable, Value.Components);
            return;
        }
    }
    PShaderParameterValues::Write(State.Values, Parameter.Variable, Parameter.Default);
}

void PShaderParameters::CheckSetValue(PShaderState& State, const PShader& Shader, const PSetValue& Value)
{
    const PString Mismatch = PShaderParameterValues::GetMismatch(
        State.Parameters, Shader.GetDesc().VirtualPath, Value.Name, Value.Components);
    if (Mismatch.IsEmpty())
    {
        for (int32 Index = State.ReportedNames.Num() - 1; Index >= 0; --Index)
        {
            if (State.ReportedNames[Index] == Value.Name)
            {
                State.ReportedNames.RemoveAt(Index);
            }
        }
        return;
    }
    if (State.ReportedNames.Contains(Value.Name))
    {
        return;
    }

    State.ReportedNames.Add(Value.Name);
    PE_LOG(LogShader, Warning, "{}", Mismatch);
}
