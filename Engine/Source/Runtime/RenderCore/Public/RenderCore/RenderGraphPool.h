#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/Texture.h"

class PDevice;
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

    // What added the pass: "hook <name>", "after <pass>" or "replaces <pass>". Empty for the frame itself.
    PString Origin;
};

// Keeps what a PRenderGraph needs in the next frame. Not thread-safe.
class PRenderGraphPool
{
public:
    static constexpr int32 UnusedFrameLimit = 8;

    // All must outlive the pool.
    PRenderGraphPool(PDevice& InDevice, PShaderLibrary& ShaderLibrary, PPipelineCache& InPipelineCache);

    // Destroys the textures.
    ~PRenderGraphPool();

    PRenderGraphPool(const PRenderGraphPool&) = delete;
    PRenderGraphPool& operator=(const PRenderGraphPool&) = delete;

    // Call once per frame after PRenderGraph::Execute(). Destroys textures no graph used for UnusedFrameLimit frames.
    void EndFrame();

    int32 GetTextureCount() const;

    // Of the graph that ran last.
    const PArray<PRenderGraphPassInfo>& GetPasses() const;

private:
    friend class PRenderGraph;

    struct PPooledTexture
    {
        PTextureHandle Texture;
        int32 UnusedFrameCount = 0;
        bool bAcquired = false;
    };

    struct PReportedError
    {
        PName PassName;
        PName TextureName;

        friend bool operator==(const PReportedError&, const PReportedError&) = default;
    };

    // The texture may hold anything.
    PTextureHandle AcquireTexture(const PTextureDesc& Desc, PName Name);

    // Commands recorded later may use the texture for something else.
    void ReleaseTexture(PTextureHandle Texture);

    // Returns true only the first time for the same names. Either may be empty.
    bool MarkReported(PName PassName, PName TextureName);

    PDevice& Device;
    PPipelineCache& PipelineCache;

    // Of every fullscreen pass.
    PShaderHandle FullscreenVertexShader;
    PArray<PPooledTexture> Textures;
    PArray<PRenderGraphPassInfo> Passes;
    PArray<PReportedError> ReportedErrors;
};
