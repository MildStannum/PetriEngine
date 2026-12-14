#pragma once

#include "Core/CoreTypes.h"
#include "Core/Result.h"

class PCommandList;
class PEngine;
class PRenderGraph;

enum class PSceneChange : uint8
{
    // PEngine::LoadScene() or NewScene() replaced the entities.
    Replaced,

    // The editor made or destroyed entities to undo or redo an edit, or took the scene back to before it was played.
    // The entities that were there before and after keep their handles.
    Restored,
};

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

    // Called outside the frame when the texture that the frame ends in has a new size, but not for the first size of
    // the window. See PEngine::SetViewportSize().
    virtual void OnResize(PEngine&, int32 /*Width*/, int32 /*Height*/)
    {
    }

    // Also called from Initialize(), if it loads a scene. Find the entities that the application uses again here.
    virtual void OnSceneChanged(PEngine&, PSceneChange)
    {
    }

    // Called outside the frame when the user closes the window, and after PEngine::RequestExit(). The program goes on
    // if it returns false.
    virtual bool CanClose(PEngine&)
    {
        return true;
    }

    // Called before Update() in the frames in which PEngine::IsPlaying() and not IsPlayPaused(), with the same
    // DeltaSeconds. What moves with the time of the game belongs here. The editor undoes what it did to the scene, but
    // not to the application.
    virtual void UpdatePlay(PEngine&, float /*DeltaSeconds*/)
    {
    }

    // Called every frame before BuildRenderGraph(), also while the editor stops the time. ImGui functions can be called
    // here. DeltaSeconds is 0 in the first frame and at most PEngine::MaxDeltaSeconds.
    virtual void Update(PEngine&, float /*DeltaSeconds*/)
    {
    }

    // Called every frame between Update() and BuildRenderGraph(), after the engine recorded its copies. Record the ones
    // that the passes of the application need, such as PRenderer::Upload() of another renderer.
    virtual void Upload(PEngine&, PCommandList&)
    {
    }

    // Called every frame. Add the passes that draw the scene here. They run after this function returns.
    // The textures of PSceneResource are already in the graph and cleared, so write to them with PLoadAction::Load.
    // For post process, register hooks with PEngine::GetRenderExtensions() in Initialize().
    virtual void BuildRenderGraph(PEngine&, PRenderGraph&)
    {
    }
};
