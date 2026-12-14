#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"

// Of the scopes with this name in one frame.
struct PCpuFrameTime
{
    PName Name;

    // The sum. Includes the scopes inside.
    double Seconds = 0.0;
    int32 Count = 0;
};

// The average of a frame.
struct PCpuTime
{
    PName Name;

    // Negative until there is one.
    float Milliseconds = -1.0f;
    float Count = 0.0f;
};

// The times of the parts of a frame on one thread. Scopes on other threads do nothing.
class PCpuTimes
{
public:
    // Seconds between the changes of the averages, which are of the frames between.
    static constexpr double AveragePeriod = 0.5;

    // From now on, the times are of the calling thread. Call it once. The other functions are for this thread only,
    // except for Begin() and End().
    static void SetThread();

    // Returns what End() needs. Use PE_CPU_SCOPE.
    static int32 Begin(PName Name);
    static void End(int32 Index, double Seconds);

    // Call it between two frames, outside of all scopes.
    static void EndFrame();

    // Both in the order in which the names came first. A name leaves the averages when no frame of a period had it.
    static const PArray<PCpuTime>& GetAverages();

    // Of the last frame.
    static const PArray<PCpuFrameTime>& GetFrameTimes();
};

class PCpuScope
{
public:
    explicit PCpuScope(PName Name);
    ~PCpuScope();

    PCpuScope(const PCpuScope&) = delete;
    PCpuScope& operator=(const PCpuScope&) = delete;

private:
    int32 Index = 0;
    double StartSeconds = 0.0;
};

#define PE_CPU_SCOPE_JOIN_INNER(Left, Right) Left##Right
#define PE_CPU_SCOPE_JOIN(Left, Right) PE_CPU_SCOPE_JOIN_INNER(Left, Right)

// Adds the time until the end of the block to the name. Takes about 50 ns, so do not use it for every draw.
#define PE_CPU_SCOPE(Text)                                               \
    static const PName PE_CPU_SCOPE_JOIN(CpuScopeName, __LINE__) = Text; \
    const PCpuScope PE_CPU_SCOPE_JOIN(CpuScope, __LINE__)(PE_CPU_SCOPE_JOIN(CpuScopeName, __LINE__))
