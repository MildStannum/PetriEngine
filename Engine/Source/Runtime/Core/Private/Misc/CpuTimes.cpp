#include "Core/Misc/CpuTimes.h"

#include "Core/Platform/PlatformTime.h"

namespace
{
// Since the period started.
struct PPeriodTime
{
    double Seconds = 0.0;
    int32 Count = 0;
};

thread_local bool bTimesOfThread = false;

// The same names in the same order in all three.
PArray<PCpuFrameTime> CurrentTimes;
PArray<PPeriodTime> PeriodTimes;
PArray<PCpuTime> Averages;

PArray<PCpuFrameTime> LastFrameTimes;
double PeriodStart = 0.0;
int32 PeriodFrameCount = 0;
}

void PCpuTimes::SetThread()
{
    bTimesOfThread = true;
}

int32 PCpuTimes::Begin(PName Name)
{
    if (!bTimesOfThread)
    {
        return IndexNone;
    }
    for (int32 Index = 0; Index < CurrentTimes.Num(); ++Index)
    {
        if (CurrentTimes[Index].Name == Name)
        {
            return Index;
        }
    }
    PeriodTimes.Emplace();
    Averages.Add({Name});
    return CurrentTimes.Add({Name});
}

void PCpuTimes::End(int32 Index, double Seconds)
{
    if (Index != IndexNone)
    {
        CurrentTimes[Index].Seconds += Seconds;
        ++CurrentTimes[Index].Count;
    }
}

void PCpuTimes::EndFrame()
{
    LastFrameTimes.Clear();
    for (int32 Index = 0; Index < CurrentTimes.Num(); ++Index)
    {
        PCpuFrameTime& Time = CurrentTimes[Index];
        if (Time.Count > 0)
        {
            LastFrameTimes.Add(Time);
            PeriodTimes[Index].Seconds += Time.Seconds;
            PeriodTimes[Index].Count += Time.Count;
            Time.Seconds = 0.0;
            Time.Count = 0;
        }
    }
    ++PeriodFrameCount;

    const double Now = PPlatformTime::GetSeconds();
    if (Now - PeriodStart < AveragePeriod)
    {
        return;
    }
    for (int32 Index = CurrentTimes.Num() - 1; Index >= 0; --Index)
    {
        PPeriodTime& Period = PeriodTimes[Index];
        if (Period.Count == 0)
        {
            CurrentTimes.RemoveAt(Index);
            PeriodTimes.RemoveAt(Index);
            Averages.RemoveAt(Index);
            continue;
        }
        Averages[Index].Milliseconds = static_cast<float>(Period.Seconds * 1000.0 / PeriodFrameCount);
        Averages[Index].Count = static_cast<float>(Period.Count) / static_cast<float>(PeriodFrameCount);
        Period = PPeriodTime();
    }
    PeriodStart = Now;
    PeriodFrameCount = 0;
}

const PArray<PCpuTime>& PCpuTimes::GetAverages()
{
    return Averages;
}

const PArray<PCpuFrameTime>& PCpuTimes::GetFrameTimes()
{
    return LastFrameTimes;
}

PCpuScope::PCpuScope(PName Name) : Index(PCpuTimes::Begin(Name)), StartSeconds(PPlatformTime::GetSeconds())
{
}

PCpuScope::~PCpuScope()
{
    PCpuTimes::End(Index, PPlatformTime::GetSeconds() - StartSeconds);
}
