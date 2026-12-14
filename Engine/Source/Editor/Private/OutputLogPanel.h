#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Log.h"
#include "Core/Misc/Name.h"

#include <imgui.h>

// Shows the last messages of PLog.
class POutputLogPanel
{
public:
    static constexpr const char* Title = "Output Log";

    // Reads the new messages. Call it every frame, also without Draw().
    void Update();

    // bOpen becomes false when the window is closed.
    void Draw(bool& bOpen);

    // Brings the window to the front with the next Draw().
    void Focus();

    // Since the window was last seen.
    int32 GetNewErrorCount() const;

private:
    // Fatal counts as Error.
    static constexpr int32 LevelCount = 4;

    struct PMessage
    {
        PLogMessage Log;
        PName Category;

        // The other rows follow.
        uint32 FirstRowId = 0;
    };

    // One line of the text of a message.
    struct PRow
    {
        int32 Message = 0;

        // Offsets in the text.
        int32 Begin = 0;
        int32 End = 0;

        // Goes up from row to row, and stays the same while other rows come and go.
        uint32 Id = 0;
    };

    static int32 GetLevelIndex(PLogLevel Level);

    void UpdateRows();
    bool IsShown(const PMessage& Message) const;
    void DrawToolbar();
    void DrawCategoryMenu();
    void DrawRows();
    void DrawRow(const PRow& Row, float TextX);
    void ApplySelection(const ImGuiMultiSelectIO& Io);

    // IndexNone if the row is not shown.
    int32 FindRow(ImGuiSelectionUserData Id) const;
    void Copy(bool bAll) const;
    void Clear();

    PArray<PMessage> Messages;
    PArray<PLogMessage> NewMessages;
    uint64 NextNumber = 0;
    uint32 NextRowId = 0;
    int32 NewErrorCount = 0;

    // Draw() showed the window since the last Update(), and before it.
    bool bSeen = false;
    bool bWasSeen = false;

    // All that were seen, for the menu.
    PArray<PName> Categories;

    ImGuiTextFilter Filter;
    bool bShowLevels[LevelCount] = {true, true, true, true};

    // All if empty.
    PArray<PName> ShownCategories;

    // What the filters let through. Out of date while bRowsChanged.
    PArray<PRow> Rows;
    bool bRowsChanged = false;

    // Without the filters.
    int32 LevelCounts[LevelCount] = {};

    // Went away above the others since the rows were last drawn.
    int32 RemovedRowCount = 0;

    // Of the widest row that was drawn. Rows that are not drawn have no size.
    float RowWidth = 0.0f;

    // The ids of rows.
    ImGuiSelectionBasicStorage Selection;

    // The row where a range starts is still there.
    bool bHasRangeSource = false;
    bool bFocusRequested = false;
};
