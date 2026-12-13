#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/Buffer.h"

class PCommandList;
class PDevice;

// The values of the parameters that shaders declare with ShaderParameters.hlsl, one set per shader, and the buffers
// that shaders read them from. Not thread-safe.
class PShaderParameters
{
public:
    static constexpr int32 MaxComponentCount = 16;

    // Of PShaderDefaultTexture.
    static constexpr int32 DefaultTextureCount = 3;

    // Both must outlive it.
    PShaderParameters(PDevice& InDevice, const PShaderLibrary& InShaderLibrary);

    // Destroys the buffers.
    ~PShaderParameters();

    PShaderParameters(const PShaderParameters&) = delete;
    PShaderParameters& operator=(const PShaderParameters&) = delete;

    // The indices of the default textures in the descriptor heap, in the order of PShaderDefaultTexture. Every texture
    // parameter has one of them. Call it once, before the first shader compiles.
    void SetDefaultTextures(const uint32* Indices, int32 Count);

    // The value for the draw constant named ParameterIndex. Uploads the values if they changed, so do not change them
    // between two calls in one frame. PDevice::InvalidDescriptorIndex if the shader has no parameters. Call it between
    // PDevice::BeginFrame() and EndFrame().
    uint32 GetIndex(PShaderHandle Shader, PCommandList& CommandList);

    // Count is the number of components. One number sets every component. Numbers become the type of the parameter, and
    // bool is not zero. May be called before the shader compiles. Replaces what was dragged and wins over the default
    // in HLSL.
    void SetValue(PShaderHandle Shader, PStringView Name, const double* Components, int32 Count);
    void SetValue(PShaderHandle Shader, PStringView Name, double Value);

    // Forgets what SetValue() set, and every parameter becomes its default in HLSL.
    void ClearValues(PShaderHandle Shader);

    // Every parameter becomes what SetValue() set, or its default in HLSL.
    void ResetValues(PShaderHandle Shader);

    // For editors. Empty if the shader has no parameters.
    const PArray<PShaderParameter>& GetParameters(PShaderHandle Shader);

    // The bytes of all parameters. Call MarkChanged() after writing to them.
    uint8* GetValues(PShaderHandle Shader);
    void MarkChanged(PShaderHandle Shader);

private:
    struct PSetValue
    {
        PString Name;
        PArray<double> Components;
    };

    struct PShaderState
    {
        PArray<PSetValue> SetValues;

        // Of the shader with this version.
        uint32 Version = 0;
        PArray<PShaderParameter> Parameters;
        PArray<uint8> Values;

        // Values is newer than Buffer.
        bool bChanged = false;
        PBufferHandle Buffer;

        // The last parameters and their values while the shader uses none, for when it uses them again.
        PArray<PShaderParameter> KeptParameters;
        PArray<uint8> KeptValues;

        // Names in SetValues that were logged because they do not match, and still do not.
        PArray<PString> ReportedNames;
    };

    // Brings the state to the version of the shader.
    PShaderState& GetState(PShaderHandle Shader);
    void UpdateLayout(PShaderState& State, const PShader& Shader);

    // Writes what SetValue() set, or the default in HLSL.
    void ResetValue(PShaderState& State, const PShaderParameter& Parameter);

    // Logs a value that matches no parameter, once until it matches or the values are cleared.
    void CheckSetValue(PShaderState& State, const PShader& Shader, const PSetValue& Value);

    PDevice& Device;
    const PShaderLibrary& ShaderLibrary;
    uint32 DefaultTextures[DefaultTextureCount] = {};

    // By PShaderHandle::Index.
    PArray<PUniquePtr<PShaderState>> States;
};
