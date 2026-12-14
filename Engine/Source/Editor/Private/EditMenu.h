#pragma once

class PEditorHistory;
class PEditorSelection;
class PEngine;

// The "Edit" menu with its shortcuts.
class PEditMenu
{
public:
    // In the main menu bar. Update() does what was chosen.
    void DrawMenu(const PEngine& Engine, const PEditorHistory& History);

    // Selects the entity of the edit. Does nothing during play. Returns true if entities were made or destroyed.
    bool Update(PEngine& Engine, PEditorHistory& History, PEditorSelection& Selection);

private:
    void HandleShortcuts();

    // From the menu or a shortcut.
    bool bUndo = false;
    bool bRedo = false;
};
