#include "ParameterWidget.h"

#include "RenderCore/ShaderReflection.h"

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <type_traits>

namespace
{
// A scalar or a vector of up to four numbers.
bool HasNumberWidget(const PShaderVariable& Variable)
{
    const bool bNumber = Variable.BaseType == PShaderBaseType::Float || Variable.BaseType == PShaderBaseType::Int ||
                         Variable.BaseType == PShaderBaseType::Uint;
    return bNumber && Variable.Rows == 1 && Variable.Columns <= 4;
}

// A slider for Range, and a drag field for the rest. ImGui only supports half of the range of T in sliders.
template <typename T>
bool DrawNumbers(const PShaderParameter& Parameter, ImGuiDataType Type, float Speed, const char* Format, T* Values)
{
    const char* Label = Parameter.Variable.Name.CStr();
    const int Count = Parameter.Variable.Columns;
    const double Largest = static_cast<double>(std::numeric_limits<T>::max() / 2);
    const double Smallest = std::is_unsigned_v<T> ? 0.0 : -Largest;
    if (Parameter.Kind == PShaderParameterKind::Range)
    {
        const T Min = static_cast<T>(std::clamp(Parameter.Min, Smallest, Largest));
        const T Max = static_cast<T>(std::clamp(Parameter.Max, Smallest, Largest));
        return ImGui::SliderScalarN(Label, Type, Values, Count, &Min, &Max, Format);
    }
    const T Min = static_cast<T>(Smallest);
    const T Max = static_cast<T>(Largest);
    const bool bLimited = std::is_unsigned_v<T>;
    return ImGui::DragScalarN(
        Label, Type, Values, Count, Speed, bLimited ? &Min : nullptr, bLimited ? &Max : nullptr, Format);
}
}

bool PParameterWidget::CanEdit(const PShaderParameter& Parameter)
{
    const PShaderVariable& Variable = Parameter.Variable;
    if (Parameter.Kind == PShaderParameterKind::Texture)
    {
        return false;
    }
    if (Variable.BaseType == PShaderBaseType::Bool)
    {
        return Variable.Rows == 1 && Variable.Columns == 1;
    }
    if (Parameter.Kind == PShaderParameterKind::Color)
    {
        return Variable.BaseType == PShaderBaseType::Float && Variable.Rows == 1 &&
               (Variable.Columns == 3 || Variable.Columns == 4);
    }
    return HasNumberWidget(Variable);
}

bool PParameterWidget::Draw(const PShaderParameter& Parameter, uint8* Value)
{
    const PShaderVariable& Variable = Parameter.Variable;
    if (!CanEdit(Parameter))
    {
        const bool bTexture = Parameter.Kind == PShaderParameterKind::Texture;
        ImGui::Text("%s %s", bTexture ? "texture" : Variable.TypeName.CStr(), Variable.Name.CStr());
        return false;
    }
    if (Variable.BaseType == PShaderBaseType::Bool)
    {
        uint32 Bits = 0;
        std::memcpy(&Bits, Value, sizeof(Bits));
        bool bValue = Bits != 0;
        const bool bChanged = ImGui::Checkbox(Variable.Name.CStr(), &bValue);
        Bits = bValue ? 1 : 0;
        std::memcpy(Value, &Bits, sizeof(Bits));
        return bChanged;
    }
    if (Parameter.Kind == PShaderParameterKind::Color)
    {
        constexpr ImGuiColorEditFlags Flags = ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float;
        float* Color = reinterpret_cast<float*>(Value);
        return Variable.Columns == 3 ? ImGui::ColorEdit3(Variable.Name.CStr(), Color, Flags)
                                     : ImGui::ColorEdit4(Variable.Name.CStr(), Color, Flags);
    }
    switch (Variable.BaseType)
    {
        case PShaderBaseType::Float:
            return DrawNumbers(Parameter, ImGuiDataType_Float, 0.01f, "%.3f", reinterpret_cast<float*>(Value));
        case PShaderBaseType::Int:
            return DrawNumbers(Parameter, ImGuiDataType_S32, 1.0f, "%d", reinterpret_cast<int32*>(Value));
        default:
            return DrawNumbers(Parameter, ImGuiDataType_U32, 1.0f, "%u", reinterpret_cast<uint32*>(Value));
    }
}

PJsonValue PParameterWidget::ComponentToJson(PShaderBaseType Type, const uint8* Value)
{
    if (Type == PShaderBaseType::Float)
    {
        float Number = 0.0f;
        std::memcpy(&Number, Value, sizeof(Number));
        return Number;
    }
    uint32 Bits = 0;
    std::memcpy(&Bits, Value, sizeof(Bits));
    if (Type == PShaderBaseType::Bool)
    {
        return Bits != 0;
    }
    return Type == PShaderBaseType::Int ? PJsonValue(static_cast<int32>(Bits)) : PJsonValue(static_cast<int64>(Bits));
}
