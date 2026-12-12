#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "Core/Templates/Function.h"

class PRenderGraph;

// Adds passes to the graph, where it is called.
using PRenderGraphFunction = PFunction<void(PRenderGraph&)>;

// What the project adds to the frame the engine builds. Register once, not every frame, and not inside a registered
// function. Use it only on the thread that runs the frames.
class PRenderExtensions
{
public:
    // Function runs where the frame runs the hook. Lower Order first, then the order of registration.
    void AddHook(PName Hook, PRenderGraphFunction Function, int32 Order = 0);

    // Function runs right after every pass with the name is added.
    void AddPassAfter(PName Pass, PRenderGraphFunction Function);

    // Function runs instead of every pass with the name. Only the last one registered for a name is used.
    void ReplacePass(PName Pass, PRenderGraphFunction Function);

    struct PFileHook
    {
        PName Hook;
        PRenderGraphFunction Function;
        int32 Order = 0;
    };

    // Only for PPassFiles. Replaces the hooks of the last call. With the same Order, they run after those of AddHook(),
    // in the order of the array.
    void SetFileHooks(const PArray<PFileHook>& FileHooks);

private:
    friend class PRenderGraph;

    struct PExtension
    {
        // Of the hook or the pass.
        PName Name;
        PRenderGraphFunction Function;

        // Only for hooks.
        int32 Order = 0;

        // Only for hooks. See SetFileHooks().
        bool bFromFile = false;

        // Whether the log already says that nothing has the name.
        bool bReported = false;
    };

    // In the order to run.
    PArray<PExtension> Hooks;
    PArray<PExtension> PassesAfter;
    PArray<PExtension> Replacements;

    // Functions that are running now, one inside another.
    int32 RunningCount = 0;
};
