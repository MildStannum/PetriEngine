#pragma once

#include "ContentTree.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"
#include "RenderedThumbnails.h"
#include "TextureThumbnails.h"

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
    void Shutdown(PEngine& Engine);

    // Call it every frame, also without Draw(). bOpen tells whether the panel is shown.
    void Update(PEngine& Engine, bool bOpen);

    // bOpen becomes false when the window is closed.
    void Draw(
        PEngine& Engine,
        PEditorSelection& Selection,
        PEditorActions& Actions,
        PSceneFileMenu& SceneFileMenu,
        bool& bOpen);

    PRenderedThumbnails& GetRenderedThumbnails();

private:
    // A row of the list or a tile.
    struct PRow
    {
        // nullptr for a folder.
        const PContentItem* Item = nullptr;

        // An index into PContentTree::GetFolders(). Only tiles show folders.
        int32 Folder = IndexNone;

        // An asset below its source file.
        bool bChild = false;
    };

    void AddFiles(PEngine& Engine, const PArray<PPath>& Files);

    void DrawToolbar(PEngine& Engine);
    void DrawFolder(int32 FolderIndex);

    void
    DrawItems(PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PSceneFileMenu& SceneFileMenu);

    // These return the row that was double-clicked, or nullptr.
    const PRow* DrawList();
    const PRow* DrawTiles(PEngine& Engine);

    // Return true if the row was double-clicked.
    bool DrawListRow(const PRow& Row);
    bool DrawTile(PEngine& Engine, const PRow& Row, float PictureSize, float Padding);

    // What lists and tiles have in common. The row is the last item of ImGui.
    bool HandleRow(const PRow& Row);

    // Opens the menu of the current folder if the space between the rows was right-clicked.
    void RequestFolderMenu();
    void DrawMenu();
    void DrawNewFolder();
    void DrawNotices();

    // Without a picture if the type has none, or not yet.
    PThumbnail FindThumbnail(PEngine& Engine, const PContentItem& Item);

    void UpdateRows();
    void AddRows(const PContentFolder& Folder);
    void ShowFolder(const PString& VirtualPath);

    PContentTree Tree;

    // Virtual paths.
    PString CurrentFolder = PContentTree::ProjectRoot;
    PString SelectedItem;

    // The tree opens the folders above the current one.
    bool bRevealFolder = false;

    bool bShowTiles = true;
    PTextureThumbnails TextureThumbnails;
    PRenderedThumbnails RenderedThumbnails;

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
