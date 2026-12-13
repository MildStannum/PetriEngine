#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "RenderCore/ShaderReflection.h"
#include "RHI/Buffer.h"

class PCommandList;
class PDevice;

// Turns numbers into the bytes of a parameter buffer, which shaders declare with ShaderParameters.hlsl.
class PShaderParameterValues
{
public:
    // Returns nullptr if no parameter has the name.
    static const PShaderParameter* Find(const PArray<PShaderParameter>& Parameters, const PString& Name);

    // Whether the parameter can have the value. It is one number for each component of the parameter or one for all of
    // them. No numbers stand for a texture.
    static bool IsMatch(const PShaderParameter& Parameter, const PArray<double>& Components);

    // Writes to the place of the variable in Bytes. The count must match. Numbers become the type of the variable, and
    // bool is not zero.
    static void Write(PArray<uint8>& Bytes, const PShaderVariable& Variable, const PArray<double>& Components);

    // For texture parameters. TextureIndex is in the descriptor heap.
    static void WriteTexture(PArray<uint8>& Bytes, const PShaderVariable& Variable, uint32 TextureIndex);

    // Why Components cannot be given to the parameter with the name, as in IsMatch(). Empty if it
    // can.
    static PString GetMismatch(
        const PArray<PShaderParameter>& Parameters,
        PStringView ShaderPath,
        const PString& Name,
        const PArray<double>& Components);

    // Records the copy of Bytes to the constant buffer. Creates the buffer if there is none or its size does not fit.
    static void
    Upload(PDevice& Device, PCommandList& List, const PArray<uint8>& Bytes, PStringView Name, PBufferHandle& Buffer);
};
