#pragma once

#include "Core/Misc/Name.h"

// Names in the frame the engine builds. See also PFrameResource.

struct PSceneResource
{
    // Linear color before the output. R16G16B16A16Float, the size of PFrameResource::BackBuffer.
    inline static const PName SceneColor = "SceneColor";

    // D32Float, reverse-Z. The size of PFrameResource::BackBuffer.
    inline static const PName SceneDepth = "SceneDepth";
};

// For PRenderExtensions::AddHook(), in the order they run.
struct PHook
{
    inline static const PName BeforePostProcess = "BeforePostProcess";
    inline static const PName AfterPostProcess = "AfterPostProcess";
};

// For PRenderExtensions::AddPassAfter() and ReplacePass().
struct PFramePass
{
    // Clears the scene textures. Runs before every other pass.
    inline static const PName Clear = "Clear";

    // Draws the mesh entities over the passes of PApplication::BuildRenderGraph().
    inline static const PName Opaque = "Opaque";

    // Draws the mesh entities with translucent materials over the others.
    inline static const PName Translucent = "Translucent";

    // Copies SceneColor to PFrameResource::BackBuffer.
    inline static const PName Output = "Output";
};
