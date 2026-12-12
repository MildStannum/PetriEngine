#include "RenderCore/ShaderParameters.h"

#include "Core/Assert.h"
#include "Core/Misc/SimilarName.h"
#include "RenderCore/RenderCoreLog.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <utility>

namespace
{
int32 GetComponentCount(const PShaderVariable& Variable)
{
    return Variable.Rows * Variable.Columns;
}

// Values that do not fit become the nearest one.
template <typename T>
T ConvertNumber(double Value)
{
    using PLimits = std::numeric_limits<T>;
    // Also false for NaN.
    if (!(Value >= static_cast<double>(PLimits::lowest())))
    {
        return Value < 0.0 ? PLimits::lowest() : T(0);
    }
    return Value <= static_cast<double>(PLimits::max()) ? static_cast<T>(Value) : PLimits::max();
}

uint32 ToBits(double Value, PShaderBaseType Type)
{
    switch (Type)
    {
        case PShaderBaseType::Float:
            return std::bit_cast<uint32>(ConvertNumber<float>(Value));
        case PShaderBaseType::Int:
            return std::bit_cast<uint32>(ConvertNumber<int32>(Value));
        case PShaderBaseType::Uint:
            return ConvertNumber<uint32>(Value);
        case PShaderBaseType::Bool:
            return Value != 0.0 ? 1 : 0;
        case PShaderBaseType::Other:
            break;
    }
    return 0;
}

// Components holds one number for each component, or one for all of them.
void WriteValue(PArray<uint8>& Values, const PShaderVariable& Variable, const PArray<double>& Components)
{
    // Every row of a matrix starts a new register.
    constexpr uint32 RowSize = 16;
    for (int32 Index = 0; Index < GetComponentCount(Variable); ++Index)
    {
        const uint32 Row = static_cast<uint32>(Index / Variable.Columns);
        const uint32 Column = static_cast<uint32>(Index % Variable.Columns);
        const uint32 Offset = Variable.Offset + Row * RowSize + Column * static_cast<uint32>(sizeof(uint32));
        const uint32 Bits = ToBits(Components[Components.Num() == 1 ? 0 : Index], Variable.BaseType);
        PE_ASSERT(Offset + sizeof(Bits) <= static_cast<uint32>(Values.Num()));
        std::memcpy(Values.GetData() + Offset, &Bits, sizeof(Bits));
    }
}

const PShaderParameter* FindParameter(const PArray<PShaderParameter>& Parameters, const PString& Name)
{
    for (const PShaderParameter& Parameter : Parameters)
    {
        if (Parameter.Variable.Name == Name)
        {
            return &Parameter;
        }
    }
    return nullptr;
}

bool HasMatchingCount(const PShaderParameter& Parameter, const PArray<double>& Components)
{
    return Components.Num() == 1 || Components.Num() == GetComponentCount(Parameter.Variable);
}

// The value can move from one to the other.
bool IsSameParameter(const PShaderParameter& A, const PShaderParameter& B)
{
    return A.Variable.BaseType == B.Variable.BaseType && A.Variable.Rows == B.Variable.Rows &&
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

uint32 PShaderParameters::GetIndex(PShaderHandle Shader, PCommandList& CommandList)
{
    PShaderState& State = GetState(Shader);
    if (State.Values.IsEmpty())
    {
        return PDevice::InvalidDescriptorIndex;
    }

    if (State.bChanged)
    {
        constexpr uint64 Alignment = PDevice::ConstantBufferAlignment;
        const uint64 ValueSize = static_cast<uint64>(State.Values.Num());
        const uint64 BufferSize = (ValueSize + Alignment - 1) / Alignment * Alignment;
        if (State.Buffer.IsValid() && Device.GetBuffer(State.Buffer).GetDesc().Size != BufferSize)
        {
            Device.DestroyBuffer(std::exchange(State.Buffer, {}));
        }
        if (!State.Buffer.IsValid())
        {
            PBufferDesc Desc;
            Desc.Size = BufferSize;
            Desc.Usage = PBufferUsage::ConstantBuffer;
            const PShaderDesc& ShaderDesc = ShaderLibrary.GetShader(Shader).GetDesc();
            State.Buffer = Device.CreateBuffer(
                Desc, PString::Format("Parameters of {} ({})", ShaderDesc.VirtualPath, ShaderDesc.EntryPoint));
        }
        CommandList.UploadBuffer(State.Buffer, 0, State.Values.GetData(), ValueSize);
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
    const PShaderParameter* Parameter = FindParameter(State.Parameters, Value->Name);
    if (Parameter && HasMatchingCount(*Parameter, Value->Components))
    {
        WriteValue(State.Values, Parameter->Variable, Value->Components);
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
        const PShaderParameter* Old = FindParameter(State.KeptParameters, Parameter.Variable.Name);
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
    for (const PSetValue& Value : State.SetValues)
    {
        if (Value.Name == Parameter.Variable.Name && HasMatchingCount(Parameter, Value.Components))
        {
            WriteValue(State.Values, Parameter.Variable, Value.Components);
            return;
        }
    }
    WriteValue(State.Values, Parameter.Variable, Parameter.Default);
}

void PShaderParameters::CheckSetValue(PShaderState& State, const PShader& Shader, const PSetValue& Value)
{
    const PShaderParameter* Parameter = FindParameter(State.Parameters, Value.Name);
    if (Parameter && HasMatchingCount(*Parameter, Value.Components))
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
    const PString& ShaderPath = Shader.GetDesc().VirtualPath;
    if (Parameter)
    {
        PE_LOG(
            LogShader,
            Warning,
            "The parameter '{}' of {} is a {}, so it cannot be set to {} numbers",
            Value.Name,
            ShaderPath,
            Parameter->Variable.TypeName,
            Value.Components.Num());
        return;
    }

    PArray<PString> Names;
    for (const PShaderParameter& Other : State.Parameters)
    {
        Names.Add(Other.Variable.Name);
    }
    PE_LOG(
        LogShader,
        Warning,
        "{} has no parameter '{}'{}",
        ShaderPath,
        Value.Name,
        PSimilarName::GetHint(Value.Name, Names));
}
