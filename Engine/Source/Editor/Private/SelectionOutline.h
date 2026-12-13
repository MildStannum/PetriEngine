#pragma once

#include "RenderCore/ShaderLibrary.h"
#include "Renderer/MeshPass.h"

class PEditorSelection;
class PEngine;
class PRenderGraph;

// Draws an outline around the meshes of the selected entity and its descendants, also where others hide them.
class PSelectionOutline
{
public:
    void Initialize(PEngine& Engine);

    // Adds nothing if there is no mesh.
    void AddPasses(PEngine& Engine, const PEditorSelection& Selection, PRenderGraph& Graph) const;

private:
    PMeshPassHandle MaskPass;
    PShaderHandle OutlineShader;
};
