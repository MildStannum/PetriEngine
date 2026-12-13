#pragma once

#include "Asset/MaterialAsset.h"
#include "Core/Containers/Map.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"

#include <imgui.h>

class PAssetManager;
class PAssetRegistry;
class PEngine;
struct PAssetInfo;
struct PShaderParameter;

// The "Material" window, which edits the values of the selected material and saves them to its file.
class PMaterialWindow
{
public:
    // The path of a material in a table. A click selects the material.
    void DrawSelectable(const PAssetManager& Manager, const PAssetInfo& Info);

    // Draws nothing if no material is selected. Call it between PGui::BeginFrame() and PGui::Render().
    void Draw(PEngine& Engine);

private:
    // Whether the material has changes that are not in its file.
    bool IsEdited(const PMaterialAsset& Asset) const;
    void MarkEdited(const PMaterialAsset& Asset);

    void DrawButtons(PAssetManager& Manager, PMaterialAssetHandle Handle, const PAssetInfo* Info);
    void DrawShadingModel(PEngine& Engine, PMaterialAssetHandle Handle);
    void DrawRenderStates(PAssetManager& Manager, PMaterialAssetHandle Handle);
    void DrawValues(PEngine& Engine, PMaterialAssetHandle Handle);
    void DrawNumbers(PAssetManager& Manager, PMaterialAssetHandle Handle, const PShaderParameter& Parameter);
    void DrawTexture(PEngine& Engine, PMaterialAssetHandle Handle, const PShaderParameter& Parameter);

    // Invalid if none is selected.
    PGuid Selected;

    // PMaterialAsset::Revision when the material was edited. The edits are gone once it is another one.
    PMap<PGuid, uint32> EditedRevisions;

    // Of the list of textures that is open.
    ImGuiTextFilter TextureFilter;
};
