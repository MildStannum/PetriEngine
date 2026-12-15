#include "ContentBrowserPanel.h"

#include "Asset/AnimationData.h"
#include "Asset/AssetImportManager.h"
#include "Asset/AssetWatcher.h"
#include "Asset/MaterialData.h"
#include "Asset/MeshData.h"
#include "Asset/ModelData.h"
#include "Asset/SkeletonData.h"
#include "Asset/TextureData.h"
#include "Core/Math/Math.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Paths.h"
#include "Core/Misc/Settings.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/Window.h"
#include "EditorActions.h"
#include "EditorLog.h"
#include "EditorSelection.h"
#include "EditorWidget.h"
#include "Gui/Gui.h"
#include "Launch/Engine.h"
#include "RHI/Device.h"
#include "SceneFileMenu.h"

// For GetTopMostPopupModal() and RenderTextEllipsis() only.
#include <imgui_internal.h>

namespace
{
constexpr const char* MenuName = "ContentMenu";
constexpr const char* TypeMenuName = "TypeMenu";
constexpr const char* NewFolderTitle = "New Folder";
constexpr const char* NoticeTitle = "Not Added";
constexpr const char* NotImportedLabel = "Not imported";
constexpr const char* ShowTilesKey = "Editor.bShowContentTiles";
constexpr ImU32 FolderColor = IM_COL32(170, 160, 135, 255);

struct PTypeColor
{
    PName Type;
    ImU32 Color = 0;
};

const PArray<PTypeColor>& GetTypeColors()
{
    static const PArray<PTypeColor> Colors = {
        {PModelData::TypeName, IM_COL32(110, 190, 255, 255)},
        {PMeshData::TypeName, IM_COL32(90, 215, 195, 255)},
        {PMaterialData::TypeName, IM_COL32(130, 215, 100, 255)},
        {PTextureData::TypeName, IM_COL32(240, 120, 110, 255)},
        {PAnimationData::TypeName, IM_COL32(190, 140, 250, 255)},
        {PSkeletonData::TypeName, IM_COL32(245, 150, 205, 255)},
        {PContentItem::SceneType, IM_COL32(245, 190, 90, 255)},
    };
    return Colors;
}

ImU32 GetTypeColor(PName Type)
{
    for (const PTypeColor& Item : GetTypeColors())
    {
        if (Item.Type == Type)
        {
            return Item.Color;
        }
    }
    return ImGui::GetColorU32(ImGuiCol_Text);
}

// The picture and a line with the name.
ImVec2 GetTileSize(float PictureSize, float Padding)
{
    return ImVec2(PictureSize + Padding * 2.0f, PictureSize + ImGui::GetTextLineHeight() + Padding * 3.0f);
}

bool HasExtension(const PPath& File, PStringView Extension)
{
    return PStringView(File.GetExtension()).EqualsIgnoreCase(Extension);
}

// What dragging and opening the item is about: the item itself, or the only model of a source file.
const PContentItem& GetMainItem(const PContentItem& Item)
{
    const PContentItem* Model = nullptr;
    for (const PContentItem& Asset : Item.Assets)
    {
        if (Asset.Type == PModelData::TypeName)
        {
            if (Model)
            {
                return Item;
            }
            Model = &Asset;
        }
    }
    return Model ? *Model : Item;
}

// The item is the last one that was drawn.
bool IsItemMenuRequested()
{
    return ImGui::IsMouseReleased(ImGuiMouseButton_Right) && ImGui::IsItemHovered();
}
}

void PContentBrowserPanel::Initialize(PEngine& Engine)
{
    Engine.GetWindow().SetFileDropEnabled(true);
    bShowTiles = PSettings::GetBool(ShowTilesKey, bShowTiles);
}

void PContentBrowserPanel::Shutdown(PEngine& Engine)
{
    TextureThumbnails.Shutdown(Engine);
    RenderedThumbnails.Shutdown(Engine);
}

void PContentBrowserPanel::Update(PEngine& Engine, bool bOpen)
{
    for (const PFileDrop& Drop : Engine.GetWindow().ConsumeFileDrops())
    {
        if (!bOpen)
        {
            ShowFolder(PContentTree::ProjectRoot);
        }
        AddFiles(Engine, Drop.Paths);
    }
    TextureThumbnails.Update(Engine);
    RenderedThumbnails.Update(Engine);
    DrawNewFolder();
    DrawNotices();
}

void PContentBrowserPanel::Draw(
    PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PSceneFileMenu& SceneFileMenu, bool& bOpen)
{
    const ImVec2 WorkPos = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 WorkSize = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowPos(ImVec2(WorkPos.x, WorkPos.y + WorkSize.y * 0.7f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(WorkSize.x * 0.7f, WorkSize.y * 0.3f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(Title, &bOpen))
    {
        if (Tree.Update(Engine))
        {
            bRowsChanged = true;
        }
        if (Tree.FindFolder(CurrentFolder) == IndexNone)
        {
            ShowFolder(PContentTree::ProjectRoot);
        }

        DrawToolbar(Engine);
        const float FoldersWidth = ImGui::GetContentRegionAvail().x * 0.25f;
        if (ImGui::BeginChild("Folders", ImVec2(FoldersWidth, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
        {
            // A click can change the current folder, but not the tree.
            for (const int32 Root : Tree.GetRoots())
            {
                DrawFolder(Root);
            }
            bRevealFolder = false;
        }
        ImGui::EndChild();
        ImGui::SameLine();
        DrawItems(Engine, Selection, Actions, SceneFileMenu);
        DrawMenu();
    }
    ImGui::End();
}

void PContentBrowserPanel::AddFiles(PEngine& Engine, const PArray<PPath>& Files)
{
    const int32 Current = Tree.FindFolder(CurrentFolder);
    PPath Directory = Current != IndexNone ? Tree.GetFolders()[Current].Directory : PPath();
    if (Directory.IsEmpty())
    {
        ShowFolder(PContentTree::ProjectRoot);
        Directory = PPaths::GetProjectContentDir();
    }
    const PResult<void> Created = PFileSystem::CreateDirectories(Directory);
    if (!Created.IsOk())
    {
        Notices.Add(Created.GetError());
        return;
    }

    // An import can be running. A .gltf file needs its buffers, and gives the textures their settings.
    PArray<PPath> SortedFiles;
    PArray<PPath> GltfFiles;
    PArray<PPath> OtherFiles;
    for (const PPath& File : Files)
    {
        const bool bBuffer = HasExtension(File, ".bin");
        (bBuffer ? SortedFiles : (HasExtension(File, ".gltf") ? GltfFiles : OtherFiles)).Add(File);
    }
    SortedFiles.Append(GltfFiles);
    SortedFiles.Append(OtherFiles);
    bool bBufferMissing = false;
    for (const PPath& File : SortedFiles)
    {
        const PString Name = File.GetFileName();
        const bool bGltfBuffer = !GltfFiles.IsEmpty() && HasExtension(File, ".bin");
        const PPath Target = Directory / PPath(Name);
        const int32 OldNoticeCount = Notices.Num();
        if (PFileSystem::IsDirectory(File))
        {
            Notices.Add(PString::Format("{}: Folders cannot be added. Drop the files in it.", Name));
        }
        else if (!bGltfBuffer && !Engine.GetAssetImportManager().CanImport(File))
        {
            Notices.Add(PString::Format("{}: Files of this type cannot be imported.", Name));
        }
        else if (bBufferMissing)
        {
            // A .gltf file would use another buffer with the same name, and textures without it get default settings.
            Notices.Add(PString::Format("{}: A .bin file that was dropped with it was not added.", Name));
        }
        else if (PFileSystem::Exists(Target))
        {
            Notices.Add(PString::Format("{}: The folder already has a file with this name.", Name));
        }
        else
        {
            // PAssetWatcher imports it.
            const PResult<void> Copied = PFileSystem::Copy(File, Target);
            if (Copied.IsOk())
            {
                PE_LOG(LogEditor, Info, "Copied {} to {}", File, Target);
            }
            else
            {
                Notices.Add(Copied.GetError());
            }
        }
        bBufferMissing |= bGltfBuffer && Notices.Num() > OldNoticeCount;
    }
    Tree.Invalidate();
}

void PContentBrowserPanel::DrawToolbar(PEngine& Engine)
{
    const float FontSize = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(FontSize * 14.0f);
    bRowsChanged |= Filter.DrawWithHint("##Search", "Search");
    ImGui::SameLine();
    if (ImGui::Button(ShownTypes.IsEmpty() ? "Types: All###Types" : "Types: Some###Types"))
    {
        ImGui::OpenPopup(TypeMenuName);
    }
    if (ImGui::BeginPopup(TypeMenuName))
    {
        if (ImGui::MenuItem("All", nullptr, ShownTypes.IsEmpty()))
        {
            ShownTypes.Clear();
            bRowsChanged = true;
        }
        ImGui::Separator();
        ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
        for (const PTypeColor& Item : GetTypeColors())
        {
            const int32 Index = ShownTypes.IndexOf(Item.Type);
            if (!ImGui::MenuItem(Item.Type.ToString().CStr(), nullptr, Index != IndexNone))
            {
                continue;
            }
            bRowsChanged = true;
            if (Index != IndexNone)
            {
                ShownTypes.RemoveAt(Index);
            }
            else
            {
                ShownTypes.Add(Item.Type);
            }
        }
        ImGui::PopItemFlag();
        ImGui::EndPopup();
    }
    for (const bool bTiles : {false, true})
    {
        ImGui::SameLine();
        ImGui::PushStyleColor(
            ImGuiCol_Button, ImGui::GetStyleColorVec4(bTiles == bShowTiles ? ImGuiCol_ButtonActive : ImGuiCol_Button));
        if (ImGui::Button(bTiles ? "Tiles" : "List") && bTiles != bShowTiles)
        {
            bShowTiles = bTiles;
            bRowsChanged = true;
            PSettings::SetBool(ShowTilesKey, bShowTiles);
        }
        ImGui::PopStyleColor();
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(CurrentFolder.CStr());
    const PString Status = Engine.GetAssetWatcher().GetStatusText();
    if (!Status.IsEmpty())
    {
        ImGui::SameLine(0.0f, FontSize);
        ImGui::TextDisabled("%s", Status.CStr());
    }
}

void PContentBrowserPanel::DrawFolder(int32 FolderIndex)
{
    const PContentFolder& Folder = Tree.GetFolders()[FolderIndex];
    ImGuiTreeNodeFlags Flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_SpanAvailWidth;
    Flags |= Folder.Folders.IsEmpty() ? ImGuiTreeNodeFlags_Leaf : ImGuiTreeNodeFlags_None;
    Flags |= Folder.VirtualPath == CurrentFolder ? ImGuiTreeNodeFlags_Selected : ImGuiTreeNodeFlags_None;
    Flags |= Tree.GetRoots().Contains(FolderIndex) ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
    if (bRevealFolder && PStringView(CurrentFolder).StartsWith(Folder.VirtualPath + "/"))
    {
        ImGui::SetNextItemOpen(true);
    }
    const bool bOpen = ImGui::TreeNodeEx(Folder.VirtualPath.CStr(), Flags, "%s", Folder.Name.CStr());
    const bool bMenu = IsItemMenuRequested();
    if (bMenu || (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()))
    {
        CurrentFolder = Folder.VirtualPath;
        bRowsChanged = true;
    }
    if (bMenu)
    {
        MenuPath = Folder.VirtualPath;
        MenuDirectory = Folder.Directory;
        bOpenMenu = true;
    }
    if (bOpen)
    {
        for (const int32 Child : Folder.Folders)
        {
            DrawFolder(Child);
        }
        ImGui::TreePop();
    }
}

void PContentBrowserPanel::DrawItems(
    PEngine& Engine, PEditorSelection& Selection, PEditorActions& Actions, PSceneFileMenu& SceneFileMenu)
{
    UpdateRows();

    // Each folder has its own table, which keeps the place where it was scrolled to.
    ImGui::PushID(CurrentFolder.CStr());
    const PRow* Opened = bShowTiles ? DrawTiles(Engine) : DrawList();
    ImGui::PopID();
    if (!Opened)
    {
        return;
    }
    if (!Opened->Item)
    {
        ShowFolder(Tree.GetFolders()[Opened->Folder].VirtualPath);
        return;
    }

    const PContentItem& Item = GetMainItem(*Opened->Item);
    if (Item.Type == PContentItem::SceneType)
    {
        const PResult<PPath> File = PPaths::ToRealPath(Item.VirtualPath);
        if (File.IsOk())
        {
            SceneFileMenu.Open(File.GetValue());
        }
    }
    else if (Item.Type == PModelData::TypeName)
    {
        const PEntityHandle Entity = Actions.PlaceModel(Engine, Item.Guid, PVector3::Zero);
        if (Entity.IsValid())
        {
            Selection.Set(Entity);
        }
    }
}

const PContentBrowserPanel::PRow* PContentBrowserPanel::DrawList()
{
    constexpr ImGuiTableFlags Flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_NoSavedSettings;
    if (!ImGui::BeginTable("Items", 2, Flags))
    {
        return nullptr;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 4.0f);
    ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableHeadersRow();

    const PRow* Opened = nullptr;
    ImGuiListClipper Clipper;
    Clipper.Begin(Rows.Num());
    while (Clipper.Step())
    {
        for (int32 Index = Clipper.DisplayStart; Index < Clipper.DisplayEnd; ++Index)
        {
            Opened = DrawListRow(Rows[Index]) ? &Rows[Index] : Opened;
        }
    }
    RequestFolderMenu();
    ImGui::EndTable();
    return Opened;
}

const PContentBrowserPanel::PRow* PContentBrowserPanel::DrawTiles(PEngine& Engine)
{
    const PRow* Opened = nullptr;
    if (ImGui::BeginChild("Tiles", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
    {
        // 96 pixels at 100% DPI scale.
        const float PictureSize = ImGui::GetFontSize() * 6.0f;
        const float Padding = ImGui::GetStyle().FramePadding.y;
        const ImVec2 TileSize = GetTileSize(PictureSize, Padding);
        const ImVec2 Spacing = ImGui::GetStyle().ItemSpacing;
        const float Width = ImGui::GetContentRegionAvail().x + Spacing.x;
        const int32 ColumnCount = PMath::Max(static_cast<int32>(Width / (TileSize.x + Spacing.x)), 1);

        ImGuiListClipper Clipper;
        Clipper.Begin((Rows.Num() + ColumnCount - 1) / ColumnCount, TileSize.y + Spacing.y);
        while (Clipper.Step())
        {
            const int32 End = PMath::Min(Clipper.DisplayEnd * ColumnCount, Rows.Num());
            for (int32 Index = Clipper.DisplayStart * ColumnCount; Index < End; ++Index)
            {
                if (Index % ColumnCount != 0)
                {
                    ImGui::SameLine();
                }
                Opened = DrawTile(Engine, Rows[Index], PictureSize, Padding) ? &Rows[Index] : Opened;
            }
        }
        RequestFolderMenu();
    }
    ImGui::EndChild();
    return Opened;
}

bool PContentBrowserPanel::DrawListRow(const PRow& Row)
{
    const PContentItem& Item = *Row.Item;
    const bool bSource = !Item.Assets.IsEmpty();
    ImGuiTreeNodeFlags Flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_NoTreePushOnOpen |
                               ImGuiTreeNodeFlags_SpanAllColumns;
    Flags |= bSource ? ImGuiTreeNodeFlags_None : ImGuiTreeNodeFlags_Leaf;

    // A double click on a source file with one model places it instead.
    Flags |= &GetMainItem(Item) == &Item ? ImGuiTreeNodeFlags_OpenOnDoubleClick : ImGuiTreeNodeFlags_None;
    Flags |= Item.VirtualPath == SelectedItem ? ImGuiTreeNodeFlags_Selected : ImGuiTreeNodeFlags_None;

    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    const float IndentWidth = ImGui::GetTreeNodeToLabelSpacing();
    if (Row.bChild)
    {
        ImGui::Indent(IndentWidth);
    }
    if (bSource)
    {
        ImGui::SetNextItemOpen(OpenSources.Contains(Item.VirtualPath));
    }
    const bool bWaits = Item.Type.IsNone() && !bSource;
    if (bWaits)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    }
    ImGui::TreeNodeEx(Item.VirtualPath.CStr(), Flags, "%s", Item.Name.CStr());
    if (bWaits)
    {
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemToggledOpen())
    {
        const int32 Index = OpenSources.IndexOf(Item.VirtualPath);
        if (Index != IndexNone)
        {
            OpenSources.RemoveAt(Index);
        }
        else
        {
            OpenSources.Add(Item.VirtualPath);
        }
        bRowsChanged = true;
    }
    const bool bOpened = HandleRow(Row);
    if (Row.bChild)
    {
        ImGui::Unindent(IndentWidth);
    }

    ImGui::TableNextColumn();
    if (!Item.Type.IsNone())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, GetTypeColor(Item.Type));
        ImGui::TextUnformatted(Item.Type.ToString().CStr());
        ImGui::PopStyleColor();
    }
    else if (bSource)
    {
        ImGui::TextDisabled("%d assets", Item.Assets.Num());
    }
    else
    {
        ImGui::TextDisabled(NotImportedLabel);
    }
    return bOpened;
}

bool PContentBrowserPanel::DrawTile(PEngine& Engine, const PRow& Row, float PictureSize, float Padding)
{
    const PContentFolder* Folder = Row.Item ? nullptr : &Tree.GetFolders()[Row.Folder];
    const PString& Name = Folder ? Folder->Name : Row.Item->Name;
    const PString& VirtualPath = Folder ? Folder->VirtualPath : Row.Item->VirtualPath;
    const PName Type = Folder ? PName() : Row.Item->Type;

    const ImVec2 Min = ImGui::GetCursorScreenPos();
    const ImVec2 TileSize = GetTileSize(PictureSize, Padding);
    const bool bSelected = VirtualPath == SelectedItem;
    ImGui::Selectable(("##" + VirtualPath).CStr(), bSelected, ImGuiSelectableFlags_AllowDoubleClick, TileSize);
    const bool bOpened = HandleRow(Row);
    if (!ImGui::IsItemVisible())
    {
        return bOpened;
    }

    ImDrawList& DrawList = *ImGui::GetWindowDrawList();
    const ImVec2 PictureMin(Min.x + Padding, Min.y + Padding);
    const ImVec2 PictureMax(PictureMin.x + PictureSize, PictureMin.y + PictureSize);
    const ImU32 TextColor = ImGui::GetColorU32(ImGuiCol_Text);
    const PThumbnail Thumbnail = Folder ? PThumbnail() : FindThumbnail(Engine, *Row.Item);
    if (Thumbnail.Texture.IsValid())
    {
        const float Width = static_cast<float>(Thumbnail.Width);
        const float Height = static_cast<float>(Thumbnail.Height);
        const float Scale = PictureSize / PMath::Max(Width, Height);
        const ImVec2 Center((PictureMin.x + PictureMax.x) * 0.5f, (PictureMin.y + PictureMax.y) * 0.5f);
        const ImVec2 HalfSize(Width * Scale * 0.5f, Height * Scale * 0.5f);
        const PTextureDesc& Desc = Engine.GetDevice().GetTexture(Thumbnail.Texture).GetDesc();
        DrawList.AddImage(
            Engine.GetGui().GetTextureId(Thumbnail.Texture),
            ImVec2(Center.x - HalfSize.x, Center.y - HalfSize.y),
            ImVec2(Center.x + HalfSize.x, Center.y + HalfSize.y),
            ImVec2(0.0f, 0.0f),
            ImVec2(Width / static_cast<float>(Desc.Width), Height / static_cast<float>(Desc.Height)));
    }
    else
    {
        const bool bHasType = Folder || !Type.IsNone();
        const PString Label = Folder ? PString("Folder") : (bHasType ? Type.ToString() : PString(NotImportedLabel));
        const ImU32 Color = Folder ? FolderColor
                                   : (bHasType ? GetTypeColor(Type) : ImGui::GetColorU32(ImGuiCol_Button));
        const ImVec2 LabelSize = ImGui::CalcTextSize(Label.CStr());
        DrawList.AddRectFilled(PictureMin, PictureMax, Color, ImGui::GetStyle().FrameRounding);
        DrawList.AddText(
            ImVec2(
                (PictureMin.x + PictureMax.x - LabelSize.x) * 0.5f, (PictureMin.y + PictureMax.y - LabelSize.y) * 0.5f),
            bHasType ? IM_COL32(20, 20, 20, 255) : TextColor,
            Label.CStr());
    }

    const ImVec2 NameSize = ImGui::CalcTextSize(Name.CStr());
    const float NameX = PictureMin.x + PMath::Max((PictureSize - NameSize.x) * 0.5f, 0.0f);
    ImGui::RenderTextEllipsis(
        &DrawList,
        ImVec2(NameX, PictureMax.y + Padding),
        ImVec2(PictureMax.x, Min.y + TileSize.y),
        PictureMax.x,
        Name.CStr(),
        nullptr,
        &NameSize);
    return bOpened;
}

PRenderedThumbnails& PContentBrowserPanel::GetRenderedThumbnails()
{
    return RenderedThumbnails;
}

PThumbnail PContentBrowserPanel::FindThumbnail(PEngine& Engine, const PContentItem& Item)
{
    if (Item.Type == PTextureData::TypeName)
    {
        return TextureThumbnails.Get(Engine, Item.Guid);
    }
    return PRenderedThumbnails::CanRender(Item.Type) ? RenderedThumbnails.Get(Engine, Item.Guid) : PThumbnail();
}

bool PContentBrowserPanel::HandleRow(const PRow& Row)
{
    const PContentFolder* Folder = Row.Item ? nullptr : &Tree.GetFolders()[Row.Folder];
    const PString& VirtualPath = Folder ? Folder->VirtualPath : Row.Item->VirtualPath;
    const bool bMenu = IsItemMenuRequested();
    if (bMenu || ImGui::IsItemClicked() || ImGui::IsItemFocused())
    {
        SelectedItem = VirtualPath;
    }
    if (bMenu)
    {
        MenuPath = VirtualPath;
        MenuDirectory = Folder ? Folder->Directory : Tree.GetFolders()[Tree.FindFolder(CurrentFolder)].Directory;
        bOpenMenu = true;
    }
    if (Row.Item)
    {
        const PContentItem& MainItem = GetMainItem(*Row.Item);
        if (MainItem.Guid.IsValid())
        {
            PEditorWidget::DragAsset(MainItem.Type, MainItem.Guid, MainItem.Name);
        }
    }
    if (!ImGui::GetDragDropPayload() && ImGui::BeginItemTooltip())
    {
        if (bShowTiles && Row.Item)
        {
            const PString Type = Row.Item->Type.IsNone() ? PString(NotImportedLabel) : Row.Item->Type.ToString();
            ImGui::Text("%s (%s)", Row.Item->Name.CStr(), Type.CStr());
        }
        ImGui::TextUnformatted(VirtualPath.CStr());
        ImGui::EndTooltip();
    }
    return ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen();
}

void PContentBrowserPanel::RequestFolderMenu()
{
    if (!bOpenMenu && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && ImGui::IsWindowHovered())
    {
        MenuPath = CurrentFolder;
        MenuDirectory = Tree.GetFolders()[Tree.FindFolder(CurrentFolder)].Directory;
        bOpenMenu = true;
    }
}

void PContentBrowserPanel::DrawMenu()
{
    if (bOpenMenu)
    {
        ImGui::OpenPopup(MenuName);
        bOpenMenu = false;
    }
    if (!ImGui::BeginPopup(MenuName))
    {
        return;
    }
    if (ImGui::MenuItem("New Folder...", nullptr, false, !MenuDirectory.IsEmpty()))
    {
        NewFolderParent = MenuDirectory;
        NewFolderName = PString();
        bOpenNewFolder = true;
    }
    if (ImGui::MenuItem("Copy Path"))
    {
        ImGui::SetClipboardText(MenuPath.CStr());
    }
    ImGui::EndPopup();
}

void PContentBrowserPanel::DrawNewFolder()
{
    if (bOpenNewFolder)
    {
        ImGui::OpenPopup(NewFolderTitle);
        bOpenNewFolder = false;
    }
    if (!PEditorWidget::BeginDialog(NewFolderTitle))
    {
        return;
    }
    if (ImGui::IsWindowAppearing())
    {
        ImGui::SetKeyboardFocusHere();
    }
    PEditorWidget::TextField("Name", NewFolderName);
    const bool bEnter = ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Enter, false);

    // Not a path, which could lead out of the folder. Windows removes spaces and dots at the end.
    const PPath Name(NewFolderName);
    const bool bValid = !NewFolderName.IsEmpty() && Name.GetFileName() == NewFolderName &&
                        !PStringView(NewFolderName).EndsWith(" ") && !PStringView(NewFolderName).EndsWith(".");
    ImGui::Spacing();
    ImGui::BeginDisabled(!bValid);
    const bool bCreate = ImGui::Button("Create") || (bEnter && bValid);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (bCreate || ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    if (!bCreate)
    {
        return;
    }

    const PPath Directory = NewFolderParent / Name;
    const PResult<void> Created = PFileSystem::CreateDirectories(Directory);

    // The folder may have existed with another case.
    const PResult<PString> VirtualPath = PPaths::ToVirtualPath(PFileSystem::GetPathOnDisk(Directory));
    if (!Created.IsOk())
    {
        Notices.Add(Created.GetError());
    }
    else if (VirtualPath.IsOk())
    {
        Tree.Invalidate();
        ShowFolder(VirtualPath.GetValue());
    }
}

void PContentBrowserPanel::DrawNotices()
{
    // Another dialog would be closed.
    if (!Notices.IsEmpty() && !ImGui::GetTopMostPopupModal())
    {
        constexpr int32 MaxLines = 12;
        ShownNotices = PString();
        for (int32 Index = 0; Index < Notices.Num(); ++Index)
        {
            PE_LOG(LogEditor, Warning, "{}", Notices[Index]);
            if (Index < MaxLines)
            {
                ShownNotices += Notices[Index] + "\n";
            }
        }
        if (Notices.Num() > MaxLines)
        {
            ShownNotices += PString::Format("And {} more", Notices.Num() - MaxLines);
        }
        Notices.Clear();
        ImGui::OpenPopup(NoticeTitle);
    }
    if (!PEditorWidget::BeginDialog(NoticeTitle))
    {
        return;
    }
    ImGui::PushTextWrapPos(ImGui::GetMainViewport()->WorkSize.x * 0.5f);
    ImGui::TextUnformatted(ShownNotices.CStr());
    ImGui::PopTextWrapPos();
    if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void PContentBrowserPanel::UpdateRows()
{
    if (!bRowsChanged)
    {
        return;
    }
    bRowsChanged = false;
    Rows.Clear();
    const PContentFolder& Folder = Tree.GetFolders()[Tree.FindFolder(CurrentFolder)];
    if (bShowTiles && !Filter.IsActive() && ShownTypes.IsEmpty())
    {
        for (const int32 Child : Folder.Folders)
        {
            Rows.Add({nullptr, Child});
        }
    }
    AddRows(Folder);
}

void PContentBrowserPanel::AddRows(const PContentFolder& Folder)
{
    const auto AddIfShown = [this](const PContentItem& Item)
    {
        const bool bTypeShown = ShownTypes.IsEmpty() || ShownTypes.Contains(Item.Type);
        if (bTypeShown && (Filter.PassFilter(Item.Name.CStr()) || Filter.PassFilter(Item.FileName.CStr())))
        {
            Rows.Add({&Item});
        }
    };
    const bool bFiltered = Filter.IsActive() || !ShownTypes.IsEmpty();

    // Without the sources that have more than one asset.
    const bool bFlat = bShowTiles || bFiltered;
    for (const PContentItem& Item : Folder.Items)
    {
        if (!bFlat)
        {
            Rows.Add({&Item});
        }
        else if (Item.Assets.IsEmpty())
        {
            AddIfShown(Item);
        }
        if (bFlat || OpenSources.Contains(Item.VirtualPath))
        {
            for (const PContentItem& Asset : Item.Assets)
            {
                if (bFlat)
                {
                    AddIfShown(Asset);
                }
                else
                {
                    Rows.Add({&Asset, IndexNone, true});
                }
            }
        }
    }

    // A search looks below the folder too.
    if (Filter.IsActive())
    {
        for (const int32 Child : Folder.Folders)
        {
            AddRows(Tree.GetFolders()[Child]);
        }
    }
}

void PContentBrowserPanel::ShowFolder(const PString& VirtualPath)
{
    CurrentFolder = VirtualPath;
    bRevealFolder = true;
    bRowsChanged = true;
}
