#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/Pipeline.h"
#include "RHI/PixelFormat.h"

class PDevice;

// PGraphicsPipelineDesc with shaders of the library instead of bytecode.
struct PGraphicsPipelineKey
{
    PShaderHandle VertexShader;

    // Invalid for none, which needs a pipeline without color targets.
    PShaderHandle PixelShader;
    PVertexLayout VertexLayout;
    PPixelFormat ColorFormats[PGraphicsPipelineDesc::MaxColorTargets] = {};
    PPixelFormat DepthFormat = PPixelFormat::Unknown;
    PCullMode CullMode = PCullMode::Back;
    bool bDepthTest = true;
    bool bDepthWrite = true;
    PCompareFunction DepthCompare = PCompareFunction::GreaterEqual;
    int32 DepthBias = 0;
    float SlopeScaledDepthBias = 0.0f;
    bool bDepthClip = true;
    PBlendDesc Blend;

    uint64 GetHash() const;
    friend bool operator==(const PGraphicsPipelineKey&, const PGraphicsPipelineKey&) = default;
};

struct PComputePipelineKey
{
    PShaderHandle ComputeShader;

    uint64 GetHash() const;
    friend bool operator==(const PComputePipelineKey&, const PComputePipelineKey&) = default;
};

struct PPipelineError
{
    PString PipelineName;
    PString Message;
};

// Creates pipelines when they are first used, and again after their shaders change. Not thread-safe.
class PPipelineCache
{
public:
    // Both must outlive the cache.
    PPipelineCache(PDevice& InDevice, const PShaderLibrary& InShaderLibrary);
    ~PPipelineCache();

    PPipelineCache(const PPipelineCache&) = delete;
    PPipelineCache& operator=(const PPipelineCache&) = delete;

    // Use the handle only in the current frame. If the pipeline cannot be created from the current shaders, the last
    // one stays. The handle is invalid if there was none or a shader has never compiled. Skip the draw then.
    PPipelineHandle GetPipeline(const PGraphicsPipelineKey& Key);

    // Follows the same rules as GetPipeline().
    PComputePipelineHandle GetComputePipeline(const PComputePipelineKey& Key);

    // Like the functions above, but invalid if the last pipeline stayed. Use them if the values given to the shaders
    // follow the reflection, which the last pipeline does not match.
    PPipelineHandle GetCurrentPipeline(const PGraphicsPipelineKey& Key);
    PComputePipelineHandle GetCurrentComputePipeline(const PComputePipelineKey& Key);

    // Graphics and compute.
    int32 GetPipelineCount() const;

    // The pipelines that could not be created from the current shaders. Not the ones with a shader without users.
    int32 GetErrorCount() const;
    PArray<PPipelineError> GetErrors() const;

private:
    struct PEntry
    {
        PPipelineHandle Pipeline;

        // The versions of the shaders at the last attempt to create the pipeline.
        uint32 VertexVersion = 0;
        uint32 PixelVersion = 0;

        // Empty if the last attempt succeeded.
        PString Error;
    };

    struct PComputeEntry
    {
        PComputePipelineHandle Pipeline;

        // The version of the shader at the last attempt to create the pipeline.
        uint32 Version = 0;

        // Empty if the last attempt succeeded.
        PString Error;
    };

    PString GetName(const PGraphicsPipelineKey& Key) const;
    PString GetName(const PComputePipelineKey& Key) const;
    bool HasError(const PGraphicsPipelineKey& Key, const PEntry& Entry) const;
    bool HasError(const PComputePipelineKey& Key, const PComputeEntry& Entry) const;

    PDevice& Device;
    const PShaderLibrary& ShaderLibrary;
    PMap<PGraphicsPipelineKey, PEntry> Entries;
    PMap<PComputePipelineKey, PComputeEntry> ComputeEntries;
};
