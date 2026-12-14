#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"
#include "Scene/Entity.h"

class PEngine;
class PSampleRendering;

// A scene that is the same in every run, for PEngine::StartBenchmark(). Does nothing with an empty name.
class PBenchmark
{
public:
    PBenchmark() = default;

    // Without OutputFile, the file goes to Benchmarks in the Saved directory.
    PBenchmark(PStringView InName, const PPath& InOutputFile);

    bool IsEnabled() const;

    // Fails if no scene has the name.
    PResult<void> CheckName() const;

    // Whether the scene is the default one of the sample, which the caller makes.
    bool UsesDefaultScene() const;

    // Makes the other scenes, places the camera, and sets the features of the rendering.
    PResult<void> CreateScene(PEngine& Engine, PSampleRendering& Rendering, PEntityHandle Camera);
    PResult<void> Start(PEngine& Engine, const PSampleRendering& Rendering) const;

    // Moves what moves, by the same amount in every frame.
    void Update(PEngine& Engine);

private:
    // Each box has a material. Only "Materials1000" has textures in them.
    void CreateBoxes(PEngine& Engine, int32 RowCount, int32 ColumnCount, int32 MaterialCount);
    static PArray<PGuid> CreateTextures(PEngine& Engine);
    static void CreateLights(PEngine& Engine);
    static PResult<void> CreateSkinnedModels(PEngine& Engine);

    PString Name;
    PPath OutputFile;

    // Only the ones that move.
    PArray<PEntityHandle> MovingBoxes;
    int32 FrameCount = 0;
};
