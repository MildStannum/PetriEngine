#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"

enum class PShaderBaseType : uint8
{
    Float,
    Int,
    Uint,
    Bool,

    // Structs and everything else.
    Other,
};

struct PShaderVariable
{
    PString Name;

    // As written in HLSL, such as "float3" or the name of a struct.
    PString TypeName;
    PShaderBaseType BaseType = PShaderBaseType::Other;

    // 1 and 1 for scalars, 1 and N for vectors.
    uint8 Rows = 1;
    uint8 Columns = 1;

    // 0 if the variable is not an array.
    uint32 ArrayCount = 0;

    // In bytes from the start of the buffer.
    uint32 Offset = 0;
    uint32 Size = 0;

    friend bool operator==(const PShaderVariable&, const PShaderVariable&) = default;
};

struct PShaderConstantBuffer
{
    PString Name;

    // The N of register(bN).
    uint32 Register = 0;

    // Up to the end of the last variable, so it may not be a multiple of 16.
    uint32 Size = 0;

    // In the order of the declaration.
    PArray<PShaderVariable> Variables;

    friend bool operator==(const PShaderConstantBuffer&, const PShaderConstantBuffer&) = default;
};

enum class PShaderParameterKind : uint8
{
    // PE_PARAMETER
    Value,

    // PE_PARAMETER_RANGE
    Range,

    // PE_PARAMETER_COLOR
    Color,

    // PE_PARAMETER_TEXTURE. The variable is a uint, the index of a texture in the descriptor heap.
    Texture,
};

// The engine textures for texture parameters that are not set.
enum class PShaderDefaultTexture : uint8
{
    White,
    Black,

    // A flat normal map.
    Normal,
};

// Declared with ShaderParameters.hlsl.
struct PShaderParameter
{
    // The offset is from the start of the parameter buffer.
    PShaderVariable Variable;
    PShaderParameterKind Kind = PShaderParameterKind::Value;

    // One per component of the variable. Means nothing for Texture.
    PArray<double> Default;

    // Only for Texture.
    PShaderDefaultTexture DefaultTexture = PShaderDefaultTexture::White;

    // Only for Range.
    double Min = 0.0;
    double Max = 0.0;

    friend bool operator==(const PShaderParameter&, const PShaderParameter&) = default;
};

// The inputs of a compiled shader.
struct PShaderReflection
{
    // Only the buffers the shader uses, in the order of their registers.
    PArray<PShaderConstantBuffer> ConstantBuffers;

    // numthreads of a compute shader. Zero for the other stages.
    uint32 ThreadGroupSize[3] = {};

    // What the shader declares between PE_PARAMETERS_BEGIN and PE_PARAMETERS_END, in that order. Empty if the shader
    // declares none or does not use them.
    PArray<PShaderParameter> Parameters;

    // Of the buffer that holds them, up to the end of the last one. 0 if there are none.
    uint32 ParameterSize = 0;

    friend bool operator==(const PShaderReflection&, const PShaderReflection&) = default;
};
