#pragma once

#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Path.h"
#include "Scene/Entity.h"

class PEditorHistory;
class PEditorSelection;
class PEngine;
class PScene;

// Lets the time of the project flow, and takes the scene back to how it was when it stops.
class PEditorPlay
{
public:
    PEditorPlay();
    ~PEditorPlay();

    // "Play" or "Stop". Takes effect with the next ConsumeRequest().
    void DrawButton(const PEngine& Engine);

    // Alt+P and Esc. Call it before the panels, and not in the middle of a drag.
    void HandleShortcuts(const PEngine& Engine);

    // Whether to call Start(), or Stop() during play.
    bool ConsumeRequest();

    void Start(PEngine& Engine, PEditorHistory& History);
    void Stop(PEngine& Engine, PEditorSelection& Selection);

    // Call it after the panels.
    void EndFrame();

private:
    bool bRequested = false;

    // In the last frame. Esc closes a popup before HandleShortcuts().
    bool bPopupOpen = false;

    // From Start(), and null without play.
    PUniquePtr<PScene> SavedScene;
    PPath SavedFile;
    bool bSavedModified = false;
    PEntityHandle SavedCamera;
};
