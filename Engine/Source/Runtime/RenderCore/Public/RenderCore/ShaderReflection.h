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

// The inputs of a compiled shader.
struct PShaderReflection
{
    // Only the buffers the shader uses, in the order of their registers.
    PArray<PShaderConstantBuffer> ConstantBuffers;

    // numthreads of a compute shader. Zero for the other stages.
    uint32 ThreadGroupSize[3] = {};

    friend bool operator==(const PShaderReflection&, const PShaderReflection&) = default;
};
