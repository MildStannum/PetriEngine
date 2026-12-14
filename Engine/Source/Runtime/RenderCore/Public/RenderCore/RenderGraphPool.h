#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/Device.h"
#include "RHI/PixelFormat.h"
#include "RHI/Texture.h"

class PPipelineCache;

enum class PRenderGraphPassType : uint8
{
    // Function draws anything.
    Raster,

    // Draws one triangle over the target.
    Fullscreen,
    Compute,
};

struct PRenderGraphPassInfo
{
    PName Name;
    PRenderGraphPassType Type = PRenderGraphPassType::Raster;

    // A texture that is changed in place is in both.
    PArray<PName> Reads;
    PArray<PName> Writes;

    // Nothing uses the result of the pass.
    bool bCulled = false;

    // The pass uses a texture that does not exist or has no content, or its pipeline is not ready.
    bool bSkipped = false;

    // The function of PRenderExtensions::ReplacePass() ran instead.
    bool bReplaced = false;

    // Turned off with PRenderGraphPool::SetPassEnabled().
    bool bDisabled = false;

    // Average time of the passes with this name on the GPU. Negative if the pass does not run or there is none yet.
    float GpuMilliseconds = -1.0f;

    // What added the pass: "hook <name>", "after <pass>" or "replaces <pass>". Empty for the frame itself.
    PString Origin;
};

// Of the passes with this name in one frame.
struct PPassFrameTime
{
    PName PassName;
    double Seconds = 0.0;
};

enum class PDebugViewChannel : uint8
{
    Rgb,
    R,
    G,
    B,
    A,
};

// Which texture the debug view shows, and how.
struct PDebugViewDesc
{
    // The view shows what the texture holds right after this pass. None turns the view off.
    PName PassName;
    PName TextureName;
    PDebugViewChannel Channel = PDebugViewChannel::Rgb;

    // The values between these become black to white.
    float Min = 0.0f;
    float Max = 1.0f;
};

enum class PDebugViewResult : uint8
{
    // The view is off.
    Off,

    // The texture of the view holds the picture.
    Captured,

    // No pass of the frame has the name.
    NoPass,

    // The pass does not write a texture with the name.
    NoTexture,

    // The texture was imported or holds integers.
    Imported,

    // The pass or the pass of the view did not run.
    NotRun,
};

// What the graph that ran last did for the debug view.
struct PDebugViewInfo
{
    PDebugViewResult Result = PDebugViewResult::Off;

    // Of the texture the view shows. Only for Captured and NotRun. Zero if the pass was replaced or the texture does
    // not exist.
    int32 Width = 0;
    int32 Height = 0;
    PPixelFormat Format = PPixelFormat::Unknown;
};

// Keeps what a PRenderGraph needs in the next frame. Not thread-safe.
class PRenderGraphPool
{
public:
    static constexpr int32 UnusedFrameLimit = 8;

    // Textures larger than this get a heap of their own size.
    static constexpr uint64 HeapSize = 67108864;

    // The name of the pass and of the texture that the graph adds for the debug view.
    inline static const PName DebugViewName = "DebugView";

    // Seconds between the changes of the GPU times, which are the average of the time between.
    static constexpr double GpuTimePeriod = 0.5;

    // All must outlive the pool.
    PRenderGraphPool(PDevice& InDevice, PShaderLibrary& ShaderLibrary, PPipelineCache& InPipelineCache);

    // Destroys the textures.
    ~PRenderGraphPool();

    PRenderGraphPool(const PRenderGraphPool&) = delete;
    PRenderGraphPool& operator=(const PRenderGraphPool&) = delete;

    // Call once per frame after PRenderGraph::Execute() and before PDevice::EndFrame(). Destroys textures no graph used
    // for UnusedFrameLimit frames, and heaps without textures.
    void EndFrame();

    // A pass that is off does not run, and the names it writes keep meaning the textures before it. Not saved.
    void SetPassEnabled(PName PassName, bool bEnabled);
    bool IsPassEnabled(PName PassName) const;

    // Without the texture of the debug view.
    int32 GetTextureCount() const;
    int32 GetHeapCount() const;

    // The sum of the sizes of the heaps.
    uint64 GetHeapBytes() const;

    // The most memory that the textures of the last frame used at the same time, with the ones kept between frames.
    uint64 GetPeakBytes() const;

    // Of the graph that ran last.
    const PArray<PRenderGraphPassInfo>& GetPasses() const;

    // On the GPU, of the frame that it finished last when the last graph ran.
    const PArray<PPassFrameTime>& GetGpuFrameTimes() const;

    // The next graph uses it. Not saved.
    void SetDebugView(const PDebugViewDesc& Desc);
    const PDebugViewDesc& GetDebugView() const;
    const PDebugViewInfo& GetDebugViewInfo() const;

    // Invalid if there is none. After the graph ran, it is in the RenderTarget or the ShaderResource state.
    PTextureHandle GetDebugViewTexture() const;

    // Errors are logged once. Call after the passes changed, so that the same errors are logged again.
    void ForgetReportedErrors();

private:
    friend class PRenderGraph;

    struct PPooledTexture
    {
        PTextureHandle Texture;
        PMemoryHeapHandle Heap;
        uint64 Offset = 0;
        PTextureMemory Memory;
        int32 UnusedFrameCount = 0;

        // No other texture may use the memory now.
        bool bAcquired = false;
    };

    // Stays acquired until the end of the next graph.
    struct PKeptTexture
    {
        PName Name;
        PTextureHandle Texture;
    };

    struct PReportedError
    {
        PName PassName;
        PName TextureName;

        friend bool operator==(const PReportedError&, const PReportedError&) = default;
    };

    // Where a pass wrote its timestamps.
    struct PPassTimestamps
    {
        PName PassName;
        int32 BeginIndex = 0;
        int32 EndIndex = 0;
    };

    struct PPassGpuTime
    {
        PName PassName;

        // Average of the last period. Negative in the first one.
        float Milliseconds = -1.0f;

        // Since the period started.
        double Seconds = 0.0;
        int32 FrameCount = 0;

        // Of the frame that is being added. Negative if the pass is not in it.
        double FrameSeconds = -1.0;
    };

    // Finds the lowest offset that is free now. Returns false if the heap has no room.
    bool FindOffset(PMemoryHeapHandle Heap, const PTextureMemory& Memory, uint64& Offset) const;

    // The texture is in the Inactive state. Its memory is not used by any other texture until ReleaseTexture().
    PTextureHandle AcquireTexture(const PTextureDesc& Desc, PName Name);

    // Commands recorded later may use the memory for something else. The texture must be in the Inactive state.
    void ReleaseTexture(PTextureHandle Texture);

    // The texture of the debug view with this size. Call between PDevice::BeginFrame() and EndFrame(), because the GUI
    // of the frame may already use the one it replaces.
    PTextureHandle PrepareDebugViewTexture(int32 Width, int32 Height);

    // Returns true only the first time for the same names. Either may be empty.
    bool MarkReported(PName PassName, PName TextureName);

    // Call once per frame before AddTimestamps(). Adds the times of the frame that the GPU finished last.
    void UpdateGpuTimes();

    // Indices are the results of PCommandList::WriteTimestamp().
    void AddTimestamps(PName PassName, int32 BeginIndex, int32 EndIndex);

    // Negative if there is none yet.
    float GetGpuMilliseconds(PName PassName) const;

    PDevice& Device;
    PPipelineCache& PipelineCache;

    // Of every fullscreen pass.
    PShaderHandle FullscreenVertexShader;
    PShaderHandle DebugViewShader;
    PArray<PPooledTexture> Textures;

    // Of the last graph. See PRenderGraph::KeepTexture().
    PArray<PKeptTexture> KeptTextures;

    // In the order they were created.
    PArray<PMemoryHeapHandle> Heaps;

    // Of the acquired textures.
    uint64 UsedBytes = 0;

    // Of the frame that is being recorded, and of the last one.
    uint64 FramePeakBytes = 0;
    uint64 PeakBytes = 0;
    PArray<PRenderGraphPassInfo> Passes;
    PArray<PReportedError> ReportedErrors;
    PArray<PName> DisabledPasses;
    PDebugViewDesc DebugView;
    PDebugViewInfo DebugViewInfo;
    PTextureHandle DebugViewTexture;

    // For each PDevice::GetFrameIndex(), because the results come PDevice::FrameCount frames later.
    PArray<PPassTimestamps> Timestamps[PDevice::FrameCount];
    PArray<PPassGpuTime> GpuTimes;
    PArray<PPassFrameTime> GpuFrameTimes;
    double GpuTimeStart = 0.0;
    bool bTimestampLimitReported = false;
};
