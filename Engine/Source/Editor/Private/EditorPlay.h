#pragma once

#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Path.h"
#include "Scene/Entity.h"

class PEditorCamera;
class PEditorHistory;
class PEditorSelection;
class PEngine;
class PScene;

enum class PPlayRequest : uint8
{
    None,

    // Start(), or Stop() during play.
    Toggle,

    // Start(), already paused.
    Preview,

    // SetPaused(), to what it is not.
    TogglePause,
};

// Lets the time of the project flow, and takes the scene back to how it was when it stops.
class PEditorPlay
{
public:
    PEditorPlay();
    ~PEditorPlay();

    // "Play" or "Stop", and "Pause" or "Resume". They take effect with the next ConsumeRequest().
    void DrawButtons(const PEngine& Engine);

    // For the next ConsumeRequest().
    void SetRequest(PPlayRequest InRequest);

    // Alt+P and Esc. Call it before the panels, and not in the middle of a drag.
    void HandleShortcuts(const PEngine& Engine);

    // What to call now.
    PPlayRequest ConsumeRequest();

    void Start(PEngine& Engine, PEditorHistory& History);
    void Stop(PEngine& Engine, PEditorSelection& Selection, PEditorCamera& Camera);

    // Only during play. Camera goes to where the project looks from, until Stop().
    static void SetPaused(PEngine& Engine, PEditorCamera& Camera, bool bPaused);

    // Call it after the panels.
    void EndFrame();

private:
    PPlayRequest Request = PPlayRequest::None;

    // In the last frame. Esc closes a popup before HandleShortcuts().
    bool bPopupOpen = false;

    // From Start(), and null without play.
    PUniquePtr<PScene> SavedScene;
    PPath SavedFile;
    bool bSavedModified = false;
    PEntityHandle SavedCamera;
};
