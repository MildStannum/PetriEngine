#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "RHI/Texture.h"

class PDevice;

struct PRenderGraphPassInfo
{
    PName Name;
    PArray<PName> Reads;
    PArray<PName> Writes;

    // Nothing uses the result of the pass.
    bool bCulled = false;

    // The pass uses a texture that does not exist or has no content.
    bool bSkipped = false;
};

// Keeps what a PRenderGraph needs in the next frame. Not thread-safe.
class PRenderGraphPool
{
public:
    static constexpr int32 UnusedFrameLimit = 8;

    // Device must outlive the pool.
    explicit PRenderGraphPool(PDevice& InDevice);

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

    // Returns true only the first time for the same names.
    bool MarkReported(PName PassName, PName TextureName);

    PDevice& Device;
    PArray<PPooledTexture> Textures;
    PArray<PRenderGraphPassInfo> Passes;
    PArray<PReportedError> ReportedErrors;
};
