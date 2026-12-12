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
    PShaderHandle PixelShader;
    PPixelFormat ColorFormat = PPixelFormat::Unknown;
    PPixelFormat DepthFormat = PPixelFormat::Unknown;
    PCullMode CullMode = PCullMode::Back;
    bool bDepthTest = true;
    bool bDepthWrite = true;
    PCompareFunction DepthCompare = PCompareFunction::GreaterEqual;

    uint64 GetHash() const;
    friend bool operator==(const PGraphicsPipelineKey&, const PGraphicsPipelineKey&) = default;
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

    int32 GetPipelineCount() const;

    // The pipelines that could not be created from the current shaders.
    int32 GetErrorCount() const;
    const PArray<PPipelineError>& GetErrors() const;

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

    PString GetName(const PGraphicsPipelineKey& Key) const;
    void UpdateErrors();

    PDevice& Device;
    const PShaderLibrary& ShaderLibrary;
    PMap<PGraphicsPipelineKey, PEntry> Entries;
    PArray<PPipelineError> Errors;
};
