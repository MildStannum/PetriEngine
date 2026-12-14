#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Math/LinearColor.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Name.h"
#include "Core/Templates/Function.h"
#include "RenderCore/RenderExtensions.h"
#include "RenderCore/RenderGraphPool.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/Pipeline.h"
#include "RHI/PixelFormat.h"
#include "RHI/Texture.h"

#include <type_traits>

class PCommandList;
class PDevice;
class PRenderGraph;
class PRenderGraphContext;
class PRenderGraphPass;
struct PFrameConstants;
struct PGraphicsPipelineKey;
struct PViewConstants;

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
    // Where the frame ends: the back buffer, or the texture of PEngine::SetViewportSize().
    inline static const PName BackBuffer = "BackBuffer";
};

// What the function of a pass can use. Valid only during the call.
class PRenderGraphContext
{
public:
    PCommandList& GetCommandList() const;

    // Index into ResourceDescriptorHeap. Of a shader resource if the pass declared the texture with Read(), or of an
    // unordered access view if with ReadWrite().
    uint32 GetIndex(PName Name) const;

    // Index of the unordered access view of a mip of a texture that a compute pass declared with Write() or
    // ReadWrite(). Only imported textures can have more than one mip. To make one mip from another of the same texture,
    // declare it with ReadWrite(), use this view for both, and call PCommandList::UnorderedAccessBarrier() between the
    // dispatches.
    uint32 GetWriteIndex(PName Name, int32 Mip = 0) const;

    // Of a texture the pass declared.
    const PGraphTextureDesc& GetDesc(PName Name) const;

    // Whether a texture that the pass declared with ReadOptional() can be read. If not, do not call the functions above
    // with it.
    bool HasContent(PName Name) const;

    // Draws from another view until the function of the pass ends.
    void SetViewConstants(const PViewConstants& Constants) const;

    // Draws with other lights until the function of the pass ends.
    void SetFrameConstants(const PFrameConstants& Constants) const;

    // For the shaders of the pass that read PE_REGISTER_PASS_CONSTANTS. Valid until the function of the pass ends. The
    // layout must be the one of the struct in HLSL, where a member does not cross a multiple of 16 bytes.
    template <typename ConstantsType>
    void SetPassConstants(const ConstantsType& Constants) const
    {
        static_assert(std::is_trivially_copyable_v<ConstantsType>);
        SetPassConstantData(&Constants, sizeof(ConstantsType));
    }

    // Sets the formats of all targets of the pass. Not for compute passes.
    void SetTargetFormats(PGraphicsPipelineKey& Key) const;

    // Of the color targets of the pass, in the order of SV_Target.
    int32 GetColorCount() const;
    PPixelFormat GetColorFormat(int32 Index = 0) const;

    // Unknown if the pass has no depth target.
    PPixelFormat GetDepthFormat() const;

private:
    friend class PRenderGraph;

    PRenderGraphContext(PCommandList& InCommandList, const PRenderGraph& InGraph, const PRenderGraphPass& InPass);

    // Returns the address for the GPU, which is valid in this frame.
    uint64 UploadConstants(const void* Data, uint64 Size) const;
    void SetPassConstantData(const void* Data, uint64 Size) const;

    PCommandList& CommandList;
    const PRenderGraph& Graph;
    const PRenderGraphPass& Pass;
};

class PRenderGraphPass
{
public:
    // Shader is the pixel shader of a fullscreen pass or the compute shader of a compute pass.
    PRenderGraphPass(PRenderGraph& InGraph, PName InName, PRenderGraphPassType InType, PShaderHandle InShader);

    // The pass samples the texture.
    PRenderGraphPass& Read(PName TextureName);

    // The same, but the pass also runs if the texture does not exist or has no content, for example because the shader
    // of the pass that writes it has an error. Ask PRenderGraphContext::HasContent().
    PRenderGraphPass& ReadOptional(PName TextureName);

    // The pass draws to the texture. A depth format makes it the depth target, which only raster passes can have. The
    // others are SV_Target0, SV_Target1 and so on in the order of the calls, at most
    // PGraphicsPipelineDesc::MaxColorTargets. A fullscreen pass needs one, and a raster pass one or a depth target. All
    // targets must have the same size.
    // A compute pass must write every pixel, because the old content is lost. It ignores Action.
    // With Read() of the same name, the pass draws to a new texture, and the name means that one in later passes.
    PRenderGraphPass& Write(PName TextureName, PLoadAction Action = PLoadAction::Load);

    // Compute passes only. The pass reads and writes the texture in place.
    PRenderGraphPass& ReadWrite(PName TextureName);

    // The pass runs even if no texture it writes is used, and it needs no Write(). For results outside of the graph,
    // such as a buffer.
    PRenderGraphPass& AlwaysRun();

    // Fullscreen passes only. How the output of the shader is mixed with the targets. Replaces them without a call.
    PRenderGraphPass& SetBlend(const PBlendDesc& InBlend);

    // Call it once, last, and before the next pass is added. The passes that replace or follow this one are added here.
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
        bool bInPlace = false;

        // Only for reads.
        bool bOptional = false;

        // Index into PRenderGraph::Textures. IndexNone if an optional one has no content.
        int32 TextureIndex = IndexNone;
    };

    PRenderGraph& Graph;
    PName Name;
    PRenderGraphPassType Type;
    PShaderHandle Shader;
    PArray<PAccess> Reads;

    // Also has the ReadWrite() textures.
    PArray<PAccess> Writes;
    PFunction<void(PRenderGraphContext&)> Function;

    // Indices into PRenderGraph::Textures.
    int32 ColorIndices[PGraphicsPipelineDesc::MaxColorTargets] = {};
    int32 ColorCount = 0;
    int32 DepthIndex = IndexNone;

    // Only the one for the type of the pass, and not for raster passes.
    PPipelineHandle GraphicsPipeline;
    PComputePipelineHandle ComputePipeline;
    PBlendDesc Blend;
    bool bAlwaysRun = false;
    bool bSkipped = false;
    bool bUsed = false;
    bool bReplaced = false;
    bool bDisabled = false;

    // False for a pass added by a function that replaces or follows a pass with the same name.
    bool bExtendable = true;

    // See PRenderGraphPassInfo::Origin.
    const char* OriginType = "";
    PName OriginName;
};

// The passes of one frame. Issues the barriers of their textures, and gives them memory only while they are used.
// Create one per frame, only on the thread that runs the frames.
class PRenderGraph
{
public:
    // Both must outlive the graph.
    PRenderGraph(PRenderGraphPool& InPool, PRenderExtensions& InExtensions);
    ~PRenderGraph();

    PRenderGraph(const PRenderGraph&) = delete;
    PRenderGraph& operator=(const PRenderGraph&) = delete;

    void CreateTexture(PName Name, const PGraphTextureDesc& Desc);

    // The graph issues the barriers of the texture from the state it is in.
    void ImportTexture(PName Name, PTextureHandle Texture);

    // The next frame can read the texture that the name means after the last pass. Nothing is kept if no pass wrote to
    // it. The call can come before or after the passes are added. Not for imported textures.
    void KeepTexture(PName Name);

    // Adds the texture that the last frame kept as Name. Passes can only read it. It has the size it had then, so check
    // GetTextureDesc() if the window can be resized.
    // Returns false and adds nothing if the last frame kept none, for example in the first frame.
    bool ImportPrevious(PName Name, PName NewName);
    bool HasTexture(PName Name) const;

    // The reference is valid until the next texture is added.
    const PGraphTextureDesc& GetTextureDesc(PName Name) const;

    // The reference stays valid until the graph is destroyed.
    PRenderGraphPass& AddRasterPass(PName Name);

    // Draws one triangle over the targets with PixelShader. Function sets the constants.
    // The shader includes Fullscreen.hlsl and takes PFullscreenVertexOutput.
    PRenderGraphPass& AddFullscreenPass(PName Name, PShaderHandle PixelShader);

    // Function sets the constants and calls Dispatch().
    PRenderGraphPass& AddComputePass(PName Name, PShaderHandle ComputeShader);

    // The address of a PFrameConstants in upload memory of this frame. Bound before each pass.
    // Without a call, b1 is not bound.
    void SetFrameConstants(uint64 GpuAddress);

    // The address of a PViewConstants in upload memory of this frame. Bound before each pass.
    // Without a call, b2 is not bound.
    void SetViewConstants(uint64 GpuAddress);

    // Runs the functions registered for the hook, here.
    void RunHook(PName Hook);

    // Runs the passes in the order they were added, without those whose result is not used.
    // Call once, between PDevice::BeginFrame() and EndFrame().
    void Execute(PCommandList& CommandList);

private:
    friend class PRenderGraphContext;
    friend class PRenderGraphPass;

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

        // Comes from the last frame.
        bool bReadOnly = false;

        // The next frame can read it.
        bool bKept = false;

        // An earlier pass draws to it.
        bool bWritten = false;
    };

    void AddTexture(PGraphTexture&& Texture);
    PRenderGraphPass& AddPass(PName Name, PRenderGraphPassType Type, PShaderHandle Shader = {});

    // Adds the pass of the debug view if the view shows a texture of Pass.
    void AddDebugViewPass(const PRenderGraphPass& Pass);

    // Runs the functions that replace or follow the pass.
    void RunPassExtensions(const PRenderGraphPass& Pass);

    // OriginType is the first word of PRenderGraphPassInfo::Origin.
    void RunExtension(const PRenderExtensions::PExtension& Extension, const char* OriginType);

    // Returns false if the pass must be skipped.
    bool CheckTextures(const PRenderGraphPass& Pass);

    // Returns false if the shaders are not ready, so the pass must be skipped.
    bool FindPipeline(PRenderGraphPass& Pass);

    // Finds the texture that each name of the pass means.
    void ResolveTextures(PRenderGraphPass& Pass);
    void FindKeptTextures();
    void FindUsedPasses();
    void FindLifetimes();
    void BindTargets(const PRenderGraphPass& Pass, PCommandList& CommandList);
    void RunPass(int32 PassIndex, PCommandList& CommandList);

    // Releases the textures that the last frame kept, and keeps the ones of this frame.
    void UpdateKeptTextures(PCommandList& CommandList);
    void UpdatePassInfos();

    // Warns about extensions whose hook or pass is not in this frame.
    void ReportUnusedExtensions();

    PRenderGraphPool& Pool;
    PDevice& Device;
    PRenderExtensions& Extensions;
    PArray<PGraphTexture> Textures;

    // What each name means after the passes resolved so far.
    PMap<PName, int32> TextureIndices;
    PArray<PUniquePtr<PRenderGraphPass>> Passes;

    // See KeepTexture().
    PArray<PName> KeptNames;

    // The hooks that ran.
    PArray<PName> Hooks;

    // The hooks and the passes whose functions are running now, one inside another.
    PArray<PName> ActiveHooks;
    PArray<PName> ActivePasses;

    PDebugViewInfo DebugViewInfo;

    // Null if the debug view has no pass in this graph. The source is the pass whose texture it shows.
    PRenderGraphPass* DebugViewPass = nullptr;
    const PRenderGraphPass* DebugViewSource = nullptr;

    // Of the function that is running now.
    const char* OriginType = "";
    PName OriginName;
    uint64 FrameConstantsAddress = 0;
    uint64 ViewConstantsAddress = 0;
    bool bExecuted = false;
};
