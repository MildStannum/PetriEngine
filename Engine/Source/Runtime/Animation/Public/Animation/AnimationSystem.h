#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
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

    // The nodes of their clips that have no entity.
    int32 MissingNodeCount = 0;
};

// Moves the entities below each PAnimationComponent as its clip tells.
class PAnimationSystem
{
public:
    // Advances the time of the components. Do not call it while a frame is recorded, because it loads the clips.
    void Update(PScene& Scene, PAssetManager& Assets, float DeltaSeconds);

    // Forgets the entities that were found for the clips. Call it when the scene is replaced.
    void Reset();

    const PAnimationStats& GetStats() const;

private:
    // The entities that the clip of one component moves.
    struct PBinding
    {
        PEntityHandle Owner;

        // Invalid until the entities are looked for.
        PGuid Clip;
        uint32 Revision = 0;

        // One for each node of the clip. Invalid for the ones that were not found.
        PArray<PEntityHandle> Targets;
        int32 MissingCount = 0;

        // The entities have the pose of this time.
        float PoseTime = 0.0f;
        bool bPosed = false;
    };

    void UpdatePlayer(
        PScene& Scene, PAssetManager& Assets, PEntityHandle Entity, PAnimationComponent& Component, float DeltaSeconds);

    // Makes it the one at PlayerCount.
    PBinding& FindOrAddBinding(PEntityHandle Owner);
    static bool IsBound(const PBinding& Binding, const PScene& Scene, const PGuid& Clip, uint32 Revision);
    static void Bind(PBinding& Binding, const PScene& Scene, const PAnimationData& Data);
    static void Pose(const PBinding& Binding, PScene& Scene, const PAnimationData& Data, float Time);

    // In the order of the components.
    PArray<PBinding> Bindings;
    PAnimationStats Stats;
};
