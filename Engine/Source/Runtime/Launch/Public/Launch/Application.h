#pragma once

#include "Core/CoreTypes.h"
#include "Core/Result.h"
#include "RHI/Texture.h"

class PCommandList;
class PEngine;

// The part of the program that a project provides. PEngine::Run() calls it.
class PApplication
{
public:
    virtual ~PApplication() = default;

    // Called once, after the engine is ready. A failure ends Run() with exit code 1.
    virtual PResult<void> Initialize(PEngine&)
    {
        return {};
    }

    // Called once at the end, also after Initialize() failed. Destroy the resources here.
    virtual void Shutdown(PEngine&)
    {
    }

    // Called outside the frame when the swap chain has a new size, but not for the first size.
    virtual void OnResize(PEngine&, int32 /*Width*/, int32 /*Height*/)
    {
    }

    // Called every frame before Render(). ImGui functions can be called here.
    // DeltaSeconds is 0 in the first frame and at most PEngine::MaxDeltaSeconds.
    virtual void Update(PEngine&, float /*DeltaSeconds*/)
    {
    }

    // Called every frame with an open command list. BackBuffer is cleared to black and in the RenderTarget state,
    // and must be in the same state at the end.
    virtual void Render(PEngine&, PCommandList&, PTextureHandle /*BackBuffer*/)
    {
    }
};
