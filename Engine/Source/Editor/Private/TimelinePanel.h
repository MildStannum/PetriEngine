#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"
#include "Scene/Entity.h"

class PEditorPlay;
class PEditorSelection;
class PEngine;
struct PAnimationAsset;

// Moves the time of one PAnimationComponent. Only during play, so that the poses do not get into the saved scene.
class PTimelinePanel
{
public:
    static constexpr const char* Title = "Timeline";

    // Takes the closest component at or above the selected entity. Keeps the last one if there is none.
    void Update(PEngine& Engine, const PEditorSelection& Selection);

    // Loads the clip. bOpen becomes false when the window is closed.
    void Draw(PEngine& Engine, PEditorPlay& Play, bool& bOpen);

private:
    void DrawContents(PEngine& Engine, PEditorPlay& Play);

    // Makes KeyTimes those of the track with the most keys.
    void UpdateKeys(const PAnimationAsset& Clip);

    PEntityHandle Target;

    // Of this clip.
    PArray<float> KeyTimes;
    PGuid KeyClip;
    uint32 KeyRevision = 0;
};
