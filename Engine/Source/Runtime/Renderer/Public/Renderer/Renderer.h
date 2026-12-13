#pragma once

#include "Asset/MeshAsset.h"
#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "RenderCore/PipelineCache.h"
#include "Renderer/ObjectData.h"
#include "RHI/Buffer.h"

class PAssetManager;
class PCommandList;
class PDevice;
class PRenderGraphContext;
class PScene;
class PShaderLibrary;

// Draws the scene. Use it only on the thread that runs the frames.
class PRenderer
{
public:
    static constexpr int32 InitialObjectCapacity = 1024;

    // All must outlive the renderer.
    PRenderer(
        PDevice& InDevice,
        PShaderLibrary& InShaderLibrary,
        PPipelineCache& InPipelineCache,
        PAssetManager& InAssetManager);
    ~PRenderer();

    PRenderer(const PRenderer&) = delete;
    PRenderer& operator=(const PRenderer&) = delete;

    // Copies what the frame draws from the scene, and loads the meshes that are not loaded yet.
    // Call it before PDevice::BeginFrame().
    void Extract(const PScene& Scene);

    // Records the copy of the object buffer. Call it before the passes run.
    void Upload(PCommandList& List);

    // Draws the mesh entities. Call it in a raster pass with a color and a depth target.
    void DrawOpaque(PRenderGraphContext& Context);

    // Of the last Extract().
    int32 GetObjectCount() const;

private:
    struct PRenderObject
    {
        PMeshAssetHandle Mesh;
        bool bMirrored = false;
    };

    void CreateObjectBuffer(int32 Capacity);

    PDevice& Device;
    PPipelineCache& PipelineCache;
    PAssetManager& AssetManager;
    PGraphicsPipelineKey PipelineKey;

    // The render scene. Both have one item for each object.
    PArray<PRenderObject> Objects;
    PArray<PObjectData> ObjectData;

    // Holds ObjectData.
    PBufferHandle ObjectBuffer;
    int32 ObjectCapacity = 0;
};
