#include "RenderCore/RenderGraphPool.h"

#include "Core/Assert.h"
#include "RHI/Device.h"

namespace
{
bool IsSameDesc(const PTextureDesc& Left, const PTextureDesc& Right)
{
    return Left.Width == Right.Width && Left.Height == Right.Height && Left.MipCount == Right.MipCount &&
           Left.Format == Right.Format && Left.Usage == Right.Usage && Left.ClearColor == Right.ClearColor &&
           Left.ClearDepth == Right.ClearDepth;
}
}

PRenderGraphPool::PRenderGraphPool(PDevice& InDevice, PShaderLibrary& ShaderLibrary, PPipelineCache& InPipelineCache)
    : Device(InDevice),
      PipelineCache(InPipelineCache)
{
    PShaderDesc Desc;
    Desc.VirtualPath = "/Engine/Shaders/Public/Fullscreen.hlsl";
    Desc.EntryPoint = "FullscreenVertexMain";
    Desc.Stage = PShaderStage::Vertex;
    FullscreenVertexShader = ShaderLibrary.Load(Desc);
}

PRenderGraphPool::~PRenderGraphPool()
{
    for (const PPooledTexture& Pooled : Textures)
    {
        Device.DestroyTexture(Pooled.Texture);
    }
}

void PRenderGraphPool::EndFrame()
{
    for (int32 Index = Textures.Num() - 1; Index >= 0; --Index)
    {
        PPooledTexture& Pooled = Textures[Index];
        PE_ASSERT(!Pooled.bAcquired);
        ++Pooled.UnusedFrameCount;
        if (Pooled.UnusedFrameCount > UnusedFrameLimit)
        {
            Device.DestroyTexture(Pooled.Texture);
            Textures.RemoveAt(Index);
        }
    }
}

int32 PRenderGraphPool::GetTextureCount() const
{
    return Textures.Num();
}

const PArray<PRenderGraphPassInfo>& PRenderGraphPool::GetPasses() const
{
    return Passes;
}

PTextureHandle PRenderGraphPool::AcquireTexture(const PTextureDesc& Desc, PName Name)
{
    for (PPooledTexture& Pooled : Textures)
    {
        if (!Pooled.bAcquired && IsSameDesc(Device.GetTexture(Pooled.Texture).GetDesc(), Desc))
        {
            Pooled.UnusedFrameCount = 0;
            Pooled.bAcquired = true;
            Device.RenameTexture(Pooled.Texture, Name.ToString());
            return Pooled.Texture;
        }
    }

    PPooledTexture& Added = Textures.Emplace();
    Added.Texture = Device.CreateTexture(Desc, Name.ToString());
    Added.bAcquired = true;
    return Added.Texture;
}

void PRenderGraphPool::ReleaseTexture(PTextureHandle Texture)
{
    for (PPooledTexture& Pooled : Textures)
    {
        if (Pooled.Texture == Texture)
        {
            PE_ASSERT(Pooled.bAcquired);
            Pooled.bAcquired = false;
            return;
        }
    }
    PE_ASSERT(false);
}

bool PRenderGraphPool::MarkReported(PName PassName, PName TextureName)
{
    const PReportedError Reported = {PassName, TextureName};
    if (ReportedErrors.Contains(Reported))
    {
        return false;
    }
    ReportedErrors.Add(Reported);
    return true;
}
