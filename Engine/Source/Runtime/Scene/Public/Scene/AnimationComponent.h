#pragma once

#include "Core/Misc/Guid.h"

// Plays one clip on the entities below this one. PAnimationSystem finds them by the names of the nodes of the clip.
struct PAnimationComponent
{
    // An animation asset.
    PGuid Clip;

    // Seconds since the start of the clip.
    float Time = 0.0f;

    // Negative plays backwards.
    float Speed = 1.0f;
    bool bLoop = true;

    // False stops the time, but the entities still follow changes of Time.
    bool bPlaying = true;
};
