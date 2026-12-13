#pragma once

#include "Core/CoreTypes.h"
#include "Core/Misc/Json.h"
#include "RenderCore/ShaderReflection.h"

// The widget of a shader parameter in the debug UI. The values are bytes, as in the parameter buffer.
class PParameterWidget
{
public:
    // False for textures, matrices and types that are not numbers.
    static bool CanEdit(const PShaderParameter& Parameter);

    // Only shows the name if the parameter cannot be edited. Returns true if the value changed.
    static bool Draw(const PShaderParameter& Parameter, uint8* Value);

    // Value is one component.
    static PJsonValue ComponentToJson(PShaderBaseType Type, const uint8* Value);
};
