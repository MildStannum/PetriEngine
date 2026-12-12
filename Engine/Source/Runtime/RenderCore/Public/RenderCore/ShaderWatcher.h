#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Path.h"
#include "Core/Platform/FileWatcher.h"

class PShaderLibrary;

// Recompiles the shaders whose files are saved in the shader directories of the engine and the project.
class PShaderWatcher
{
public:
    // Editors change a file several times for one save.
    static constexpr double SettleSeconds = 0.1;

    // Library must outlive the watcher.
    explicit PShaderWatcher(PShaderLibrary& InLibrary);

    // Call once per frame, outside PDevice::BeginFrame() and EndFrame().
    void Tick();

private:
    void Watch(const PPath& Directory);
    void CollectChanges();

    PShaderLibrary& Library;
    PArray<PUniquePtr<PFileWatcher>> Watchers;

    // Virtual paths of the files that changed after the last compile.
    PArray<PString> ChangedFiles;

    // Some changes are unknown.
    bool bAllChanged = false;

    double FirstChangeSeconds = 0.0;
    double LastChangeSeconds = 0.0;
};
