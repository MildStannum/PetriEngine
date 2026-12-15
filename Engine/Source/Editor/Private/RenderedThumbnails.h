#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Transform.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
#include "RenderCore/ShaderLibrary.h"
#include "RenderCore/ViewConstants.h"
#include "RHI/Texture.h"
#include "Scene/Entity.h"
#include "Thumbnail.h"

class PCommandList;
class PEngine;
class PPipelineCache;
class PRenderer;
class PRenderGraph;
class PScene;
struct PAssetInfo;

// Small pictures of meshes, materials and models, drawn one after another in a scene of their own. What only a picture
// needs is loaded for it and unloaded again, except materials and skeletons.
class PRenderedThumbnails
{
public:
    static constexpr int32 Size = 128;
    static constexpr int32 MaxCount = 256;

    // A material can change in every frame. Its new picture waits until it stays the same for this many frames.
    static constexpr uint64 SettleFrameCount = 15;

    PRenderedThumbnails();
    ~PRenderedThumbnails();

    PRenderedThumbnails(const PRenderedThumbnails&) = delete;
    PRenderedThumbnails& operator=(const PRenderedThumbnails&) = delete;

    // Call it after the project registered its shading models. The pictures use the one of the engine for all of them,
    // because the ones of a project can need its passes.
    void Initialize(PEngine& Engine);

    // Also without Initialize().
    void Shutdown(PEngine& Engine);

    // Whether assets of the type have pictures.
    static bool CanRender(PName Type);

    // Call it every frame before Get().
    void Update(PEngine& Engine);

    // Call it in every frame that shows the thumbnail. Without a picture, it may have one in a later frame.
    PThumbnail Get(PEngine& Engine, const PGuid& Guid);

    // Call these every frame after Get(), in this order. Assets must not be unloaded between them.
    void Extract(PEngine& Engine);
    void Upload(PCommandList& List);
    void AddPasses(PRenderGraph& Graph);

private:
    // What a picture shows.
    struct PSource
    {
        // PAssetInfo::Revision.
        uint64 ImportRevision = 0;

        // PMaterialAsset::ChangeCount.
        uint32 ChangeCount = 0;

        friend bool operator==(const PSource&, const PSource&) = default;
    };

    struct PEntry
    {
        PTextureHandle Texture;

        // Whether a picture was started, and from what the last time.
        bool bStarted = false;
        PSource Source;

        // In the last Get(), and the frame since when it is the same.
        PSource NewSource;
        uint64 NewSourceFrame = 0;
        uint64 LastUsedFrame = 0;

        // Whether the asset could not be loaded, or some of what the picture shows. Tried again after
        // PAssetRegistry::GetRevision() changed from the one when the picture was started, or after the import that
        // ran then ended.
        bool bFailed = false;
        bool bMissingAssets = false;
        uint64 StartRevision = 0;
        bool bStartedWhileImporting = false;
    };

    struct PMeshNode
    {
        // Without the translations, from the root to the node.
        PArray<PTransform> Transforms;
        PGuid Skeleton;
    };

    static PSource FindSource(PEngine& Engine, const PGuid& Guid);

    // Starts the picture of Current.
    void Start(PEngine& Engine);

    // Returns false if nothing can be drawn.
    bool Place(PEngine& Engine);

    // Places the mesh Current as its source does. The mesh alone can lie on its side or have another size.
    void PlaceMesh(PEngine& Engine, const PAssetInfo& Info);

    // The first node that uses the mesh, in the model of the same source. Empty if there is none.
    static PMeshNode FindNode(PEngine& Engine, const PAssetInfo& Mesh);

    // The first one of the source of Current that has enough bones, for a mesh that no node uses.
    PGuid FindSkeletonWithBones(PEngine& Engine, int32 BoneCount) const;

    // Loads what the scene draws into UsedAssets, and adds what was not loaded before to LoadedAssets.
    void LoadAssets(PEngine& Engine);

    // Moves the view to where it sees everything that was placed.
    void PlaceView(PEngine& Engine);

    // Gives the picture to its entry.
    void Finish(PEngine& Engine);

    void Clear();

    // Unloads the LoadedAssets that are not in UsedAssets. Call it after the next picture loaded its own, so that what
    // both need stays.
    void UnloadUnused(PEngine& Engine);

    // Returns false if all of them are probably still shown.
    bool RemoveOldest(PEngine& Engine);

    PPipelineCache* PipelineCache = nullptr;
    PUniquePtr<PScene> Scene;
    PUniquePtr<PRenderer> Renderer;

    // Whether Renderer has the last picture.
    bool bExtracted = false;
    PShaderHandle OutputShader;
    PMap<PGuid, PEntry> Entries;
    int32 TextureCount = 0;
    uint64 Frame = 0;

    // The first one in this frame that needs a picture.
    PGuid Requested;

    // The one in the scene.
    PGuid Current;
    PEntityHandle Root;
    PViewConstants View;

    // Meshes and textures that only the pictures needed, and the ones that Current needs.
    PArray<PGuid> LoadedAssets;
    PArray<PGuid> UsedAssets;

    // Set by LoadAssets().
    bool bMissingAssets = false;

    // What Current is drawn to. Invalid while it waits for shaders.
    PTextureHandle Target;

    // Whether Target has the picture. Drawn again in every frame until no pipeline is missing.
    bool bDrawn = false;

    // The picture of the last frame, until Upload() lets ImGui read it.
    PTextureHandle NewPicture;
};
