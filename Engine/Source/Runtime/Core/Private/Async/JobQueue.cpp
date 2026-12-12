#include "Core/Async/JobQueue.h"

#include "Core/Assert.h"
#include "Core/Containers/String.h"
#include "Core/Platform/PlatformThread.h"

#include <algorithm>
#include <utility>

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
