#pragma once

#include "ContentTree.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"

#include <imgui.h>

class PEditorActions;
class PEditorSelection;
class PEngine;
class PSceneFileMenu;

// Shows the assets and the scene files in folders. Files that are dropped on the window of the program are copied to
// the folder that is shown.
class PContentBrowserPanel
{
public:
    static constexpr const char* Title = "Content Browser";

    void Initialize(PEngine& Engine);

    // Call it every frame, also without Draw(). bOpen tells whether the panel is shown.
    void Update(PEngine& Engine, bool bOpen);

    // bOpen becomes false when the window is closed.
    void Draw(
        PEngine& Engine,
        PEditorSelection& Selection,
        PEditorActions& Actions,
        PSceneFileMenu& SceneFileMenu,
        bool& bOpen);

private:
    struct PRow
    {
        const PContentItem* Item = nullptr;

        // An asset below its source file.
        bool bChild = false;
    };

    void AddFiles(PEngine& Engine, const PArray<PPath>& Files);

    void DrawToolbar(PEngine& Engine);
    void DrawFolder(int32 FolderIndex);
    void DrawRows(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PSceneFileMenu& SceneFileMenu);

    // Returns true if the item was double-clicked.
    bool DrawItem(const PRow& Row);
    void DrawMenu();
    void DrawNewFolder();
    void DrawNotices();

    void UpdateRows();
    void AddRows(const PContentFolder& Folder);
    void ShowFolder(const PString& VirtualPath);

    PContentTree Tree;

    // Virtual paths.
    PString CurrentFolder = PContentTree::ProjectRoot;
    PString SelectedItem;

    // The tree opens the folders above the current one.
    bool bRevealFolder = false;

    ImGuiTextFilter Filter;

    // Empty shows every type.
    PArray<PName> ShownTypes;

    // The source files whose assets are shown.
    PArray<PString> OpenSources;

    // Of the current folder. The items are in Tree.
    PArray<PRow> Rows;
    bool bRowsChanged = true;

    // What the menu is about.
    PString MenuPath;
    PPath MenuDirectory;
    bool bOpenMenu = false;

    PPath NewFolderParent;
    PString NewFolderName;
    bool bOpenNewFolder = false;

    // Wait for the dialog.
    PArray<PString> Notices;
    PString ShownNotices;
};
