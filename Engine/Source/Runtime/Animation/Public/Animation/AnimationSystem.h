#pragma once

#include "Asset/SkeletonAsset.h"
#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Transform.h"
#include "Core/Misc/Guid.h"
#include "Scene/Entity.h"

class PAssetManager;
class PScene;
struct PAnimationComponent;
struct PAnimationData;

// Of the last PAnimationSystem::Update().
struct PAnimationStats
{
    // The components that have a clip.
    int32 PlayerCount = 0;

    // Of their clips.
    int32 TrackCount = 0;

    // The nodes of their clips that have no entity, no bone and no morph targets.
    int32 MissingNodeCount = 0;
};

// Moves the entities below each PAnimationComponent as its clip tells, the bones of each PSkeletonComponent below it,
// and the weights of each PMorphComponent below it. The root bones of a skeleton are found like siblings of its entity.
class PAnimationSystem
{
public:
    // Advances the time of the components, unless DeltaSeconds is 0. Do not call it while a frame is recorded, because
    // it loads the clips and the skeletons.
    void Update(PScene& Scene, PAssetManager& Assets, float DeltaSeconds);

    // Forgets the entities that were found for the clips. Call it when the scene is replaced.
    void Reset();

    const PAnimationStats& GetStats() const;

private:
    struct PSkeletonBinding
    {
        PEntityHandle Entity;
        PSkeletonAssetHandle Skeleton;
        uint32 Revision = 0;

        // One for each node of the clip. IndexNone for the ones that were not found. Empty if none was found.
        PArray<int32> Bones;

        // The pose, relative to the parents. Empty if the clip moves no bones.
        PArray<PTransform> Locals;
    };

    // What the clip of one component moves.
    struct PBinding
    {
        PEntityHandle Owner;

        // Invalid until the entities are looked for.
        PGuid Clip;
        uint32 Revision = 0;

        // One for each node of the clip. Invalid for the ones that were not found.
        PArray<PEntityHandle> Targets;
        PArray<PSkeletonBinding> Skeletons;

        // The entities whose PMorphComponent the tracks with weights write, one for each track. Invalid for the others.
        PArray<PEntityHandle> MorphTargets;
        int32 MissingCount = 0;

        // The entities and the bones have the pose of this time.
        float PoseTime = 0.0f;
        bool bPosed = false;
    };

    void UpdatePlayer(
        PScene& Scene, PAssetManager& Assets, PEntityHandle Entity, PAnimationComponent& Component, float DeltaSeconds);

    // Makes it the one at PlayerCount.
    PBinding& FindOrAddBinding(PEntityHandle Owner);

    // Adds the skeletons of the entities below Parent to SkeletonsFound.
    void FindSkeletons(const PScene& Scene, PAssetManager& Assets, PEntityHandle Parent);
    bool IsBound(const PBinding& Binding, const PScene& Scene, const PGuid& Clip, uint32 Revision) const;
    void Bind(PBinding& Binding, const PScene& Scene, const PAssetManager& Assets, const PAnimationData& Data) const;
    static void
    Pose(PBinding& Binding, PScene& Scene, const PAssetManager& Assets, const PAnimationData& Data, float Time);

    // In the order of the components.
    PArray<PBinding> Bindings;

    // Without Bones and Locals. A member to keep its memory.
    PArray<PSkeletonBinding> SkeletonsFound;
    PAnimationStats Stats;
};
