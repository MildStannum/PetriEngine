#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Name.h"
#include "Core/Result.h"
#include "Launch/Benchmark.h"

class PEngine;

// Collects the times of PEngine::StartBenchmark().
class PBenchmarkRun
{
public:
    explicit PBenchmarkRun(const PBenchmarkDesc& InDesc);

    // Call it after PCpuTimes::EndFrame(). Seconds is the time of the frame.
    void AddFrame(PEngine& Engine, double Seconds);
    bool IsFinished() const;

    // Also logs a summary.
    PResult<void> Save(PEngine& Engine) const;

private:
    struct PTotalTime
    {
        PName Name;
        double Seconds = 0.0;
        int32 Count = 0;
    };

    static void AddTime(PArray<PTotalTime>& Times, PName Name, double Seconds, int32 Count);

    // Returns true when the measurement can start.
    bool UpdateWarmup(PEngine& Engine, double Seconds);
    PJsonValue MakeFrameJson(const PArray<double>& SortedSeconds) const;

    PBenchmarkDesc Desc;

    // From the start of the process to the end of the first frame, which has its Present().
    double StartupSeconds = 0.0;
    int32 WarmupFrameCount = 0;
    double WarmupSeconds = 0.0;
    PArray<double> FrameSeconds;
    PArray<PTotalTime> CpuTimes;
    PArray<PTotalTime> GpuTimes;
};
