#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Result.h"
#include "Core/Templates/Function.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/Pipeline.h"
#include "RHI/PixelFormat.h"

#include <condition_variable>
#include <mutex>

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

class PJobQueue;

// Creates pipelines when they are first used, and again after their shaders change. Not thread-safe.
class PPipelineCache
{
public:
    // All must outlive the cache.
    PPipelineCache(PDevice& InDevice, const PShaderLibrary& InShaderLibrary, PJobQueue& InJobQueue);

    // Waits for the pipelines that are being created.
    ~PPipelineCache();

    PPipelineCache(const PPipelineCache&) = delete;
    PPipelineCache& operator=(const PPipelineCache&) = delete;

    // At first, the functions below return when the pipeline is created. In the background, they return at once, and
    // the new pipeline is there after a later Tick().
    void SetBackground(bool bInBackground);
    bool IsBackground() const;

    // Call once per frame after PShaderLibrary::Tick(), outside PDevice::BeginFrame() and EndFrame(). Pipelines only
    // change here in the background.
    void Tick();

    // For PShaderLibrary::SetApplyCondition(). Creates the pipelines of the last frame again from the shaders that wait
    // to be applied. Returns false until all of them are there, so that they change together with the shaders.
    bool PrepareNext();

    // Use the handle only in the current frame. If the pipeline cannot be created from the current shaders or is still
    // being created, the last one stays. The handle is invalid if there was none or a shader has never compiled. Skip
    // the draw then.
    PPipelineHandle GetPipeline(const PGraphicsPipelineKey& Key);

    // Follows the same rules as GetPipeline().
    PComputePipelineHandle GetComputePipeline(const PComputePipelineKey& Key);

    // Like the functions above, but invalid if the last pipeline stayed. Use them if the values given to the shaders
    // follow the reflection, which the last pipeline does not match.
    PPipelineHandle GetCurrentPipeline(const PGraphicsPipelineKey& Key);
    PComputePipelineHandle GetCurrentComputePipeline(const PComputePipelineKey& Key);

    // Graphics and compute.
    int32 GetPipelineCount() const;

    // The ones that are being created in the background.
    int32 GetCreatingCount() const;

    // The pipelines that could not be created from the current shaders. Not the ones with a shader without users.
    int32 GetErrorCount() const;
    PArray<PPipelineError> GetErrors() const;

private:
    // Of the shaders of a pipeline. 0 for a shader without bytecode, and for the pixel shader if there is none.
    struct PVersions
    {
        uint32 Shader = 0;
        uint32 PixelShader = 0;

        bool IsValid() const;
        friend bool operator==(const PVersions&, const PVersions&) = default;
    };

    template <typename PipelineType>
    struct PEntry
    {
        PHandle<PipelineType> Pipeline;

        // At the last attempt to create the pipeline.
        PVersions Versions;

        // Empty if the last attempt succeeded.
        PString Error;

        // Of the attempt in the background, and its result until Tick() can use it. Invalid if there is none.
        PVersions NextVersions;
        PUniquePtr<PResult<PipelineType>> Next;

        // The value of TickNumber at the last use.
        uint64 LastUsedTick = 0;
    };

    // What a job returns.
    template <typename KeyType, typename PipelineType>
    struct PCreated
    {
        KeyType Key;
        PVersions Versions;
        PResult<PipelineType> Pipeline;
    };

    template <typename KeyType, typename PipelineType>
    using PEntries = PMap<KeyType, PEntry<PipelineType>>;

    template <typename KeyType, typename PipelineType>
    using PCreatedArray = PArray<PCreated<KeyType, PipelineType>>;

    // Returns nullptr if a shader has never compiled.
    template <typename KeyType, typename PipelineType>
    const PEntry<PipelineType>* Use(PEntries<KeyType, PipelineType>& Map, const KeyType& Key);

    template <typename KeyType, typename PipelineType>
    PHandle<PipelineType> GetCurrent(PEntries<KeyType, PipelineType>& Map, const KeyType& Key);

    // Creates the pipeline on the threads of the job queue. With bNext, from the shaders that wait to be applied.
    template <typename KeyType, typename PipelineType>
    void AddJob(
        const KeyType& Key,
        PEntry<PipelineType>& Entry,
        bool bNext,
        PCreatedArray<KeyType, PipelineType>& CreatedPipelines);

    template <typename KeyType, typename PipelineType>
    void TakeCreated(PEntries<KeyType, PipelineType>& Map, PCreatedArray<KeyType, PipelineType>& CreatedPipelines);

    template <typename KeyType, typename PipelineType>
    bool PrepareNext(PEntries<KeyType, PipelineType>& Map, PCreatedArray<KeyType, PipelineType>& CreatedPipelines);

    template <typename KeyType, typename PipelineType>
    void
    SetResult(const KeyType& Key, PEntry<PipelineType>& Entry, const PVersions& Versions, PResult<PipelineType> Result);

    PVersions GetVersions(const PGraphicsPipelineKey& Key, bool bNext) const;
    PVersions GetVersions(const PComputePipelineKey& Key, bool bNext) const;

    // Functions that create the pipeline on any thread. They keep copies of the bytecode.
    PFunction<PResult<PGraphicsPipeline>()> MakeFunction(const PGraphicsPipelineKey& Key, bool bNext) const;
    PFunction<PResult<PComputePipeline>()> MakeFunction(const PComputePipelineKey& Key, bool bNext) const;

    PString GetName(const PGraphicsPipelineKey& Key) const;
    PString GetName(const PComputePipelineKey& Key) const;
    bool IsUsed(const PGraphicsPipelineKey& Key) const;
    bool IsUsed(const PComputePipelineKey& Key) const;

    PDevice& Device;
    const PShaderLibrary& ShaderLibrary;
    PJobQueue& JobQueue;
    PEntries<PGraphicsPipelineKey, PGraphicsPipeline> Entries;
    PEntries<PComputePipelineKey, PComputePipeline> ComputeEntries;
    bool bBackground = false;
    uint64 TickNumber = 0;

    // The jobs whose results were not taken yet.
    int32 JobCount = 0;

    // The only members that the threads of the job queue write.
    std::mutex CreatedMutex;
    std::condition_variable CreatedAdded;
    PCreatedArray<PGraphicsPipelineKey, PGraphicsPipeline> Created;
    PCreatedArray<PComputePipelineKey, PComputePipeline> CreatedCompute;
};
