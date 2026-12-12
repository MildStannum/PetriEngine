#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/CoreTypes.h"
#include "Core/Math/LinearColor.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Name.h"
#include "Core/Templates/Function.h"
#include "RHI/PixelFormat.h"
#include "RHI/Texture.h"

class PCommandList;
class PDevice;
class PRenderGraph;
class PRenderGraphContext;
class PRenderGraphPass;
class PRenderGraphPool;

struct PGraphTextureDesc
{
    int32 Width = 1;
    int32 Height = 1;
    PPixelFormat Format = PPixelFormat::Unknown;
    PLinearColor ClearColor = {0.0f, 0.0f, 0.0f, 1.0f};
    float ClearDepth = 0.0f;

    friend bool operator==(const PGraphTextureDesc&, const PGraphTextureDesc&) = default;
};

enum class PLoadAction : uint8
{
    // Draws over what the texture holds.
    Load,

    // Clears to the clear value of the texture first.
    Clear,
};

// Names of the textures the engine gives to every graph.
struct PFrameResource
{
    inline static const PName BackBuffer = "BackBuffer";
};

// What the function of a pass can use. Valid only during the call.
class PRenderGraphContext
{
public:
    PCommandList& GetCommandList() const;

    // Index into ResourceDescriptorHeap of a texture the pass declared with Read().
    uint32 GetIndex(PName Name) const;

    // Of a texture the pass declared.
    const PGraphTextureDesc& GetDesc(PName Name) const;

    // Of the targets of the pass, for the pipeline.
    PPixelFormat GetColorFormat() const;

    // Unknown if the pass has no depth target.
    PPixelFormat GetDepthFormat() const;

private:
    friend class PRenderGraph;

    PRenderGraphContext(PCommandList& InCommandList, const PRenderGraph& InGraph, const PRenderGraphPass& InPass);

    PCommandList& CommandList;
    const PRenderGraph& Graph;
    const PRenderGraphPass& Pass;
};

class PRenderGraphPass
{
public:
    explicit PRenderGraphPass(PName InName);

    // The pass samples the texture.
    PRenderGraphPass& Read(PName TextureName);

    // The pass draws to the texture. A depth format makes it the depth target. Every pass needs one color target.
    // With Read() of the same name, the pass draws to a new texture, and the name means that one in later passes.
    PRenderGraphPass& Write(PName TextureName, PLoadAction Action = PLoadAction::Load);

    // Function runs inside PRenderGraph::Execute() if the pass is used.
    void Execute(PFunction<void(PRenderGraphContext&)> InFunction);

private:
    friend class PRenderGraph;
    friend class PRenderGraphContext;

    struct PAccess
    {
        PName Name;

        // Only for writes.
        PLoadAction Action = PLoadAction::Load;

        // Index into PRenderGraph::Textures.
        int32 TextureIndex = IndexNone;
    };

    PName Name;
    PArray<PAccess> Reads;
    PArray<PAccess> Writes;
    PFunction<void(PRenderGraphContext&)> Function;

    // Indices into PRenderGraph::Textures.
    int32 ColorIndex = IndexNone;
    int32 DepthIndex = IndexNone;
    bool bSkipped = false;
    bool bUsed = false;
};

// The passes of one frame. Issues the barriers of their textures, and gives them memory only while they are used.
// Create one per frame, only on the thread that runs the frames.
class PRenderGraph
{
public:
    // Pool must outlive the graph.
    explicit PRenderGraph(PRenderGraphPool& InPool);
    ~PRenderGraph();

    PRenderGraph(const PRenderGraph&) = delete;
    PRenderGraph& operator=(const PRenderGraph&) = delete;

    void CreateTexture(PName Name, const PGraphTextureDesc& Desc);

    // The graph issues the barriers of the texture from the state it is in.
    void ImportTexture(PName Name, PTextureHandle Texture);
    bool HasTexture(PName Name) const;

    // The reference is valid until the next texture is added.
    const PGraphTextureDesc& GetTextureDesc(PName Name) const;

    // The reference stays valid until the graph is destroyed.
    PRenderGraphPass& AddRasterPass(PName Name);

    // Runs the passes in the order they were added, without those whose result is not used.
    // Call once, between PDevice::BeginFrame() and EndFrame().
    void Execute(PCommandList& CommandList);

private:
    friend class PRenderGraphContext;

    struct PGraphTexture
    {
        PName Name;
        PGraphTextureDesc Desc;
        PTextureHandle Handle;
        PTextureUsage Usage = PTextureUsage::None;

        // Only for used passes.
        int32 FirstPass = IndexNone;
        int32 LastPass = IndexNone;
        bool bImported = false;

        // An earlier pass draws to it.
        bool bWritten = false;
    };

    void AddTexture(PGraphTexture&& Texture);

    // Returns false if the pass must be skipped.
    bool CheckTextures(const PRenderGraphPass& Pass);

    // Finds the texture that each name of the pass means.
    void ResolveTextures(PRenderGraphPass& Pass);
    void FindUsedPasses();
    void FindLifetimes();
    void RunPass(int32 PassIndex, PCommandList& CommandList);
    void UpdatePassInfos();

    PRenderGraphPool& Pool;
    PDevice& Device;
    PArray<PGraphTexture> Textures;

    // What each name means after the passes resolved so far.
    PMap<PName, int32> TextureIndices;
    PArray<PUniquePtr<PRenderGraphPass>> Passes;
    bool bExecuted = false;
};
