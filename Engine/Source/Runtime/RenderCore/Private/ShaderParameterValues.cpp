#include "RenderCore/ShaderParameterValues.h"

#include "Core/Assert.h"
#include "Core/Misc/SimilarName.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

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
}

const PShaderParameter* PShaderParameterValues::Find(const PArray<PShaderParameter>& Parameters, const PString& Name)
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

bool PShaderParameterValues::IsMatch(const PShaderParameter& Parameter, const PArray<double>& Components)
{
    if (Parameter.Kind == PShaderParameterKind::Texture)
    {
        return Components.IsEmpty();
    }
    return Components.Num() == 1 || Components.Num() == GetComponentCount(Parameter.Variable);
}

void PShaderParameterValues::Write(
    PArray<uint8>& Bytes, const PShaderVariable& Variable, const PArray<double>& Components)
{
    // Every row of a matrix starts a new register.
    constexpr uint32 RowSize = 16;
    for (int32 Index = 0; Index < GetComponentCount(Variable); ++Index)
    {
        const uint32 Row = static_cast<uint32>(Index / Variable.Columns);
        const uint32 Column = static_cast<uint32>(Index % Variable.Columns);
        const uint32 Offset = Variable.Offset + Row * RowSize + Column * static_cast<uint32>(sizeof(uint32));
        const uint32 Bits = ToBits(Components[Components.Num() == 1 ? 0 : Index], Variable.BaseType);
        PE_ASSERT(Offset + sizeof(Bits) <= static_cast<uint32>(Bytes.Num()));
        std::memcpy(Bytes.GetData() + Offset, &Bits, sizeof(Bits));
    }
}

void PShaderParameterValues::WriteTexture(PArray<uint8>& Bytes, const PShaderVariable& Variable, uint32 TextureIndex)
{
    PE_ASSERT(Variable.Offset + sizeof(TextureIndex) <= static_cast<uint32>(Bytes.Num()));
    std::memcpy(Bytes.GetData() + Variable.Offset, &TextureIndex, sizeof(TextureIndex));
}

PString PShaderParameterValues::GetMismatch(
    const PArray<PShaderParameter>& Parameters,
    PStringView ShaderPath,
    const PString& Name,
    const PArray<double>& Components)
{
    if (const PShaderParameter* Parameter = Find(Parameters, Name))
    {
        if (IsMatch(*Parameter, Components))
        {
            return {};
        }
        const bool bTexture = Parameter->Kind == PShaderParameterKind::Texture;
        return PString::Format(
            "The parameter '{}' of {} is a {}, so it cannot be set to {}",
            Name,
            ShaderPath,
            bTexture ? PString("texture") : Parameter->Variable.TypeName,
            Components.IsEmpty() ? PString("a texture") : PString::Format("{} numbers", Components.Num()));
    }

    PArray<PString> Names;
    for (const PShaderParameter& Parameter : Parameters)
    {
        Names.Add(Parameter.Variable.Name);
    }
    return PString::Format("{} has no parameter '{}'{}", ShaderPath, Name, PSimilarName::GetHint(Name, Names));
}

void PShaderParameterValues::Upload(
    PDevice& Device, PCommandList& List, const PArray<uint8>& Bytes, PStringView Name, PBufferHandle& Buffer)
{
    constexpr uint64 Alignment = PDevice::ConstantBufferAlignment;
    const uint64 Size = static_cast<uint64>(Bytes.Num());
    const uint64 BufferSize = (Size + Alignment - 1) / Alignment * Alignment;
    if (Buffer.IsValid() && Device.GetBuffer(Buffer).GetDesc().Size != BufferSize)
    {
        Device.DestroyBuffer(std::exchange(Buffer, {}));
    }
    if (!Buffer.IsValid())
    {
        PBufferDesc Desc;
        Desc.Size = BufferSize;
        Desc.Usage = PBufferUsage::ConstantBuffer;
        Buffer = Device.CreateBuffer(Desc, Name);
    }
    List.UploadBuffer(Buffer, 0, Bytes.GetData(), Size);
}
