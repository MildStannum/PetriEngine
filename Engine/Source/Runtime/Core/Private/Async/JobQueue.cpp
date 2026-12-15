#include "Core/Async/JobQueue.h"

#include "Core/Assert.h"
#include "Core/Containers/String.h"
#include "Core/Platform/PlatformThread.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <utility>

namespace
{
thread_local const PJobQueue* CurrentQueue = nullptr;

// Shared by the threads of one ParallelFor(). A job can start after ParallelFor() has returned, so the jobs keep it
// alive. Such a job finds no index left and does not touch Function.
struct PParallelForState
{
    PParallelForState(int32 InCount, const PFunction<void(int32)>& InFunction) : Count(InCount), Function(InFunction)
    {
    }

    void Run()
    {
        for (int32 Index = NextIndex++; Index < Count; Index = NextIndex++)
        {
            Function(Index);
            if (++FinishedCount == Count)
            {
                FinishedCount.notify_all();
            }
        }
    }

    void Wait() const
    {
        for (int32 Finished = FinishedCount; Finished < Count; Finished = FinishedCount)
        {
            FinishedCount.wait(Finished);
        }
    }

    const int32 Count;
    const PFunction<void(int32)>& Function;
    std::atomic<int32> NextIndex = 0;
    std::atomic<int32> FinishedCount = 0;
};
}

PJobQueue::PJobQueue(int32 ThreadCount)
{
    PE_ASSERT(ThreadCount >= 0);
    const int32 Count = ThreadCount == 0 ? GetDefaultThreadCount() : ThreadCount;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Threads.Emplace(&PJobQueue::RunThread, this, Index);
    }
}

PJobQueue::~PJobQueue()
{
    {
        const std::scoped_lock Lock(Mutex);
        bStopping = true;
    }
    JobAdded.notify_all();
    for (std::thread& Thread : Threads)
    {
        Thread.join();
    }
}

void PJobQueue::Add(PFunction<void()> Job)
{
    PE_ASSERT(Job);
    {
        const std::scoped_lock Lock(Mutex);
        Jobs.Add(std::move(Job));
    }
    JobAdded.notify_one();
}

void PJobQueue::ParallelFor(int32 Count, const PFunction<void(int32)>& Function)
{
    PE_ASSERT(Count >= 0 && Function);
    const std::shared_ptr<PParallelForState> State = std::make_shared<PParallelForState>(Count, Function);
    const int32 HelperCount = CurrentQueue == this ? std::max(0, GetThreadCount() - 2) : GetThreadCount();
    const int32 JobCount = std::min(Count - 1, HelperCount);
    for (int32 Index = 0; Index < JobCount; ++Index)
    {
        Add(
            [State]()
            {
                State->Run();
            });
    }

    // This thread can finish everything by itself, so it does not depend on the jobs being started.
    State->Run();
    State->Wait();
}

int32 PJobQueue::GetThreadCount() const
{
    return Threads.Num();
}

int32 PJobQueue::GetDefaultThreadCount()
{
    return std::clamp(PPlatformThread::GetLogicalCoreCount() - 1, 1, MaxThreadCount);
}

void PJobQueue::RunThread(int32 Index)
{
    PPlatformThread::SetCurrentThreadName(PString::Format("Job {}", Index));
    CurrentQueue = this;
    while (const PFunction<void()> Job = TakeJob())
    {
        Job();
    }
}

PFunction<void()> PJobQueue::TakeJob()
{
    std::unique_lock Lock(Mutex);
    while (NextJob == Jobs.Num())
    {
        // A job that is still running may add more, but then its own thread takes them.
        if (bStopping)
        {
            return {};
        }
        JobAdded.wait(Lock);
    }

    PFunction<void()> Job = std::move(Jobs[NextJob]);
    ++NextJob;
    if (NextJob == Jobs.Num())
    {
        Jobs.Clear();
        NextJob = 0;
    }
    return Job;
}
