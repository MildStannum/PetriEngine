#pragma once

#include "Core/Containers/String.h"
#include "Scene/Entity.h"

class PEditorActions;
class PEditorSelection;
class PEngine;

// The tree of the entities in the scene.
class POutlinerPanel
{
public:
    static constexpr const char* Title = "Outliner";

    // bOpen becomes false when the window is closed.
    void Draw(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, bool& bOpen);

private:
    void DrawTree(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions);
    void DrawEntity(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PEntityHandle Entity);
    void DrawRenameField(PEngine& Engine, PEditorActions& Actions);

    // Makes the last item a place to drop entities on. An invalid NewParent makes them roots.
    void DrawDropTarget(PEngine& Engine, const PEditorActions& Actions, PEntityHandle NewParent);
    void DrawMenu(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions);
    void HandleShortcuts(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions);

    void BeginRename(PEngine& Engine, PEntityHandle Entity);
    void FinishRename(PEngine& Engine, PEditorActions& Actions);
    void Duplicate(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PEntityHandle Entity);

    // Invalid if none is renamed.
    PEntityHandle RenamedEntity;
    PString NewName;
    bool bFocusRename = false;
    bool bRenameDrawn = false;

    // The next tree opens its ancestors and scrolls to it.
    PEntityHandle RevealedEntity;

    // Dropped in this frame. The tree changes after it is drawn.
    PEntityHandle DroppedEntity;
    PEntityHandle DropParent;
};
