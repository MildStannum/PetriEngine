#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "RenderCore/ShaderLibrary.h"
#include "Renderer/MeshPass.h"
#include "RHI/Buffer.h"
#include "Scene/Entity.h"

class PEditorSelection;
class PEngine;
class PRenderGraph;

// Selects the entity whose mesh is at a pixel of the viewport. Draws the index of each object, without the jitter of
// the view, and reads the pixel back some frames later so that the CPU does not wait for the GPU.
class PViewportPicker
{
public:
    void Initialize(PEngine& Engine);
    void Shutdown(PEngine& Engine);

    // Call it every frame before Request(). Selects none if there was no mesh.
    void Update(PEngine& Engine, PEditorSelection& Selection);

    // Forgets the request whose result did not come yet.
    void Request(int32 InX, int32 InY);

    // Adds nothing without a request. Draws it again in every frame until no pipeline is missing.
    void AddPasses(PEngine& Engine, PRenderGraph& Graph);

private:
    PMeshPassHandle MeshPass;
    PShaderHandle ReadShader;

    // Holds one index. The shader writes to the first one.
    PBufferHandle ResultBuffer;
    PBufferHandle ReadbackBuffer;
    int32 X = 0;
    int32 Y = 0;
    bool bRequested = false;

    // Until the result is there. 0 if none is on its way.
    int32 FramesLeft = 0;

    // PRenderer::GetObjectEntities() in the frame that drew the indices.
    PArray<PEntityHandle> Entities;
};
