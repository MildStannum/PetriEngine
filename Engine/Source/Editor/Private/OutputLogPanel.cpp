#include "OutputLogPanel.h"

#include "Core/Math/Math.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace
{
constexpr const char* CategoryMenuName = "CategoryMenu";
constexpr const char* LevelNames[] = {"Verbose", "Info", "Warning", "Error"};

ImU32 GetLevelColor(int32 Level)
{
    const ImU32 Colors[] = {
        ImGui::GetColorU32(ImGuiCol_TextDisabled),
        ImGui::GetColorU32(ImGuiCol_Text),
        IM_COL32(240, 200, 80, 255),
        IM_COL32(255, 110, 95, 255),
    };
    return Colors[Level];
}

// Of the text, without the line breaks at its end.
int32 GetTextLength(const PString& Text)
{
    int32 Length = Text.Length();
    while (Length > 0 && (Text.CStr()[Length - 1] == '\n' || Text.CStr()[Length - 1] == '\r'))
    {
        --Length;
    }
    return Length;
}

int32 CountLines(const PString& Text)
{
    return static_cast<int32>(std::count(Text.CStr(), Text.CStr() + GetTextLength(Text), '\n')) + 1;
}
}

void POutputLogPanel::Update()
{
    bWasSeen = std::exchange(bSeen, false);
    NewMessages.Clear();
    PLog::GetHistory(NextNumber, NewMessages);
    if (NewMessages.IsEmpty())
    {
        return;
    }
    NextNumber = NewMessages.Last().Number + 1;
    bRowsChanged = true;
    for (PLogMessage& New : NewMessages)
    {
        PMessage Message;
        Message.Category = PName(New.Category);
        Message.FirstRowId = NextRowId;
        NextRowId += static_cast<uint32>(CountLines(New.Text));
        NewErrorCount += New.Level >= PLogLevel::Error ? 1 : 0;
        if (!Categories.Contains(Message.Category))
        {
            Categories.Add(Message.Category);
        }
        Message.Log = std::move(New);
        Messages.Add(std::move(Message));
    }

    const int32 ExcessCount = Messages.Num() - PLog::HistoryCount;
    if (ExcessCount > 0)
    {
        std::move(Messages.Begin() + ExcessCount, Messages.End(), Messages.Begin());
        Messages.SetNum(PLog::HistoryCount);
    }
}

void POutputLogPanel::Draw(bool& bOpen)
{
    if (std::exchange(bFocusRequested, false))
    {
        ImGui::SetNextWindowFocus();
    }

    // A position would also undock the window, which may be about to dock for the first time.
    const ImVec2 WorkSize = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(WorkSize.x * 0.7f, WorkSize.y * 0.3f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(Title, &bOpen))
    {
        // A new window is open in its first frame, even if its tab is behind another.
        if (!ImGui::IsWindowAppearing())
        {
            NewErrorCount = 0;
            bSeen = true;
        }
        UpdateRows();
        DrawToolbar();
        UpdateRows();
        DrawRows();
    }
    ImGui::End();
}

void POutputLogPanel::Focus()
{
    bFocusRequested = true;
}

int32 POutputLogPanel::GetNewErrorCount() const
{
    return bWasSeen ? 0 : NewErrorCount;
}

int32 POutputLogPanel::GetLevelIndex(PLogLevel Level)
{
    return PMath::Min(static_cast<int32>(Level), LevelCount - 1);
}

void POutputLogPanel::UpdateRows()
{
    if (!std::exchange(bRowsChanged, false))
    {
        return;
    }
    const uint32 FirstId = Messages.IsEmpty() ? NextRowId : Messages[0].FirstRowId;
    for (const PRow& Row : Rows)
    {
        if (Row.Id >= FirstId)
        {
            break;
        }
        ++RemovedRowCount;
    }

    Rows.Clear();
    std::fill(std::begin(LevelCounts), std::end(LevelCounts), 0);
    for (int32 Index = 0; Index < Messages.Num(); ++Index)
    {
        const PMessage& Message = Messages[Index];
        ++LevelCounts[GetLevelIndex(Message.Log.Level)];
        if (!IsShown(Message))
        {
            continue;
        }
        const char* Text = Message.Log.Text.CStr();
        const int32 Length = GetTextLength(Message.Log.Text);
        uint32 Id = Message.FirstRowId;
        int32 Begin = 0;
        while (Begin <= Length)
        {
            const int32 Next = static_cast<int32>(std::find(Text + Begin, Text + Length, '\n') - Text);
            const int32 End = Next > Begin && Text[Next - 1] == '\r' ? Next - 1 : Next;
            Rows.Add({Index, Begin, End, Id++});
            Begin = Next + 1;
        }
    }
}

bool POutputLogPanel::IsShown(const PMessage& Message) const
{
    if (!bShowLevels[GetLevelIndex(Message.Log.Level)])
    {
        return false;
    }
    if (!ShownCategories.IsEmpty() && !ShownCategories.Contains(Message.Category))
    {
        return false;
    }
    const PString& Text = Message.Log.Text;
    return !Filter.IsActive() || Filter.PassFilter(Text.CStr(), Text.CStr() + Text.Length());
}

void POutputLogPanel::DrawToolbar()
{
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    bool bChanged = Filter.DrawWithHint("##Search", "Search");
    for (int32 Level = 0; Level < LevelCount; ++Level)
    {
        // The part after ### keeps the box the same while the count changes.
        const PString Label = PString::Format("{0} ({1})###{0}", LevelNames[Level], LevelCounts[Level]);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, GetLevelColor(Level));
        bChanged |= ImGui::Checkbox(Label.CStr(), &bShowLevels[Level]);
        ImGui::PopStyleColor();
    }
    ImGui::SameLine();
    if (ImGui::Button(ShownCategories.IsEmpty() ? "Categories: All###Categories" : "Categories: Some###Categories"))
    {
        ImGui::OpenPopup(CategoryMenuName);
    }
    DrawCategoryMenu();
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        Clear();
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy All"))
    {
        Copy(true);
    }
    if (bChanged)
    {
        bRowsChanged = true;
        RowWidth = 0.0f;
    }
}

void POutputLogPanel::DrawCategoryMenu()
{
    if (!ImGui::BeginPopup(CategoryMenuName))
    {
        return;
    }
    bool bChanged = false;
    if (ImGui::MenuItem("All", nullptr, ShownCategories.IsEmpty()))
    {
        ShownCategories.Clear();
        bChanged = true;
    }
    ImGui::Separator();

    // Several can be picked without opening the menu again.
    ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
    for (const PName Category : Categories)
    {
        const int32 Index = ShownCategories.IndexOf(Category);
        if (ImGui::MenuItem(Category.ToString().CStr(), nullptr, Index != IndexNone))
        {
            if (Index != IndexNone)
            {
                ShownCategories.RemoveAt(Index);
            }
            else
            {
                ShownCategories.Add(Category);
            }
            bChanged = true;
        }
    }
    ImGui::PopItemFlag();
    ImGui::EndPopup();
    if (bChanged)
    {
        bRowsChanged = true;
        RowWidth = 0.0f;
    }
}

void POutputLogPanel::DrawRows()
{
    if (ImGui::BeginChild("Rows", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar))
    {
        // Follows the new rows at the end. Elsewhere, the rows that are seen stay in place.
        const bool bFollow = ImGui::GetScrollY() >= ImGui::GetScrollMaxY();
        float Shift = 0.0f;
        if (RemovedRowCount > 0 && !bFollow)
        {
            // The scroll changes in the next frame, so the rows are lower in this one.
            const float RemovedHeight = static_cast<float>(RemovedRowCount) * ImGui::GetTextLineHeightWithSpacing();
            Shift = PMath::Min(RemovedHeight, ImGui::GetScrollY());
            ImGui::SetScrollY(ImGui::GetScrollY() - Shift);
        }
        RemovedRowCount = 0;

        // Keeps the scroll bar while the wide rows are not drawn.
        const ImVec2 Start = ImGui::GetCursorPos();
        ImGui::Dummy(ImVec2(RowWidth, Shift));
        ImGui::SetCursorPos(ImVec2(Start.x, Start.y + Shift));

        const float Spacing = ImGui::GetFontSize();
        float CategoryWidth = 0.0f;
        for (const PName Category : Categories)
        {
            CategoryWidth = PMath::Max(CategoryWidth, ImGui::CalcTextSize(Category.ToString().CStr()).x);
        }
        const float TextX = ImGui::CalcTextSize("00000.000").x + CategoryWidth + Spacing * 2.0f;

        ImGuiMultiSelectFlags Flags = ImGuiMultiSelectFlags_ClearOnClickVoid | ImGuiMultiSelectFlags_BoxSelect1d;
        if (!bHasRangeSource)
        {
            // The keyboard can still be on a row that went away, and ImGui asserts if a range starts nowhere.
            Flags |= ImGuiMultiSelectFlags_NoRangeSelect;
        }
        ImGuiMultiSelectIO* Io = ImGui::BeginMultiSelect(Flags, Selection.Size, Rows.Num());
        ApplySelection(*Io);
        ImGuiListClipper Clipper;
        Clipper.Begin(Rows.Num());
        const int32 Source = FindRow(Io->RangeSrcItem);
        bHasRangeSource = Source != IndexNone;
        if (bHasRangeSource)
        {
            Clipper.IncludeItemByIndex(Source);
        }
        else if (Io->RangeSrcItem >= 0)
        {
            Io->RangeSrcReset = true;
        }
        while (Clipper.Step())
        {
            for (int32 Index = Clipper.DisplayStart; Index < Clipper.DisplayEnd; ++Index)
            {
                DrawRow(Rows[Index], TextX);
            }
        }

        // Before EndMultiSelect(), for which a click on the menu is one on no row otherwise, and clears the selection.
        if (ImGui::BeginPopupContextWindow())
        {
            if (ImGui::MenuItem("Copy", "Ctrl+C", false, Selection.Size > 0))
            {
                Copy(false);
            }
            if (ImGui::MenuItem("Copy All"))
            {
                Copy(true);
            }
            ImGui::EndPopup();
        }
        if (bFollow)
        {
            // Before EndMultiSelect(), which scrolls the other way while a box is dragged up.
            ImGui::SetScrollHereY(1.0f);
        }
        ApplySelection(*ImGui::EndMultiSelect());
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
        {
            Copy(false);
        }
    }
    ImGui::EndChild();
}

void POutputLogPanel::DrawRow(const PRow& Row, float TextX)
{
    const PMessage& Message = Messages[Row.Message];
    ImGui::PushID(static_cast<int>(Row.Id));
    ImGui::SetNextItemSelectionUserData(Row.Id);
    ImGui::Selectable("##Row", Selection.Contains(Row.Id));
    ImGui::PopID();

    ImGui::PushStyleColor(ImGuiCol_Text, GetLevelColor(GetLevelIndex(Message.Log.Level)));
    const float Left = ImGui::GetStyle().WindowPadding.x;
    if (Row.Id == Message.FirstRowId)
    {
        ImGui::SameLine(Left);
        ImGui::Text("%9.3f", Message.Log.Seconds);
        ImGui::SameLine(Left + ImGui::CalcTextSize("00000.000").x + ImGui::GetFontSize());
        ImGui::TextUnformatted(Message.Category.ToString().CStr());
    }
    ImGui::SameLine(Left + TextX);
    const char* Text = Message.Log.Text.CStr();
    ImGui::TextUnformatted(Text + Row.Begin, Text + Row.End);
    RowWidth = PMath::Max(RowWidth, TextX + ImGui::GetItemRectSize().x);
    ImGui::PopStyleColor();
}

void POutputLogPanel::ApplySelection(const ImGuiMultiSelectIO& Io)
{
    for (const ImGuiSelectionRequest& Request : Io.Requests)
    {
        const bool bAll = Request.Type == ImGuiSelectionRequestType_SetAll;
        if (bAll)
        {
            Selection.Clear();
        }
        if (bAll && !Request.Selected)
        {
            continue;
        }
        for (const PRow& Row : Rows)
        {
            if (bAll || (Row.Id >= Request.RangeFirstItem && Row.Id <= Request.RangeLastItem))
            {
                Selection.SetItemSelected(Row.Id, Request.Selected);
            }
        }
    }
}

int32 POutputLogPanel::FindRow(ImGuiSelectionUserData Id) const
{
    for (int32 Index = 0; Index < Rows.Num(); ++Index)
    {
        if (Rows[Index].Id == Id)
        {
            return Index;
        }
    }
    return IndexNone;
}

void POutputLogPanel::Copy(bool bAll) const
{
    PString Text;
    for (const PRow& Row : Rows)
    {
        if (!bAll && !Selection.Contains(Row.Id))
        {
            continue;
        }
        const PMessage& Message = Messages[Row.Message];
        if (Row.Id == Message.FirstRowId)
        {
            Text += PString::Format("{:.3f} {}: ", Message.Log.Seconds, Message.Category);
            if (Message.Log.Level != PLogLevel::Info)
            {
                Text += PString::Format("{}: ", LevelNames[GetLevelIndex(Message.Log.Level)]);
            }
        }
        Text += PStringView(Message.Log.Text.CStr() + Row.Begin, Row.End - Row.Begin);
        Text += "\n";
    }
    if (!Text.IsEmpty())
    {
        ImGui::SetClipboardText(Text.CStr());
    }
}

void POutputLogPanel::Clear()
{
    Messages.Clear();
    Selection.Clear();
    RowWidth = 0.0f;
    bRowsChanged = true;
}
