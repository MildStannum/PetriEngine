#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Templates/Function.h"

#include <condition_variable>
#include <mutex>
#include <thread>

// Runs jobs on background threads.
class PJobQueue
{
public:
    static constexpr int32 MaxThreadCount = 8;

    // 0 picks GetDefaultThreadCount().
    explicit PJobQueue(int32 ThreadCount = 0);

    // Runs every job that was added, then stops the threads.
    ~PJobQueue();

    PJobQueue(const PJobQueue&) = delete;
    PJobQueue& operator=(const PJobQueue&) = delete;

    // Thread-safe, also inside a job. Jobs start in the order they were added.
    void Add(PFunction<void()> Job);

    // Calls Function(Index) for every index from 0 to Count - 1, on the threads of the queue and on the calling thread,
    // and returns when all calls have returned. Can be called inside a job: then it leaves one thread of the queue to
    // the other jobs, such as the ones that are added later.
    void ParallelFor(int32 Count, const PFunction<void(int32)>& Function);

    int32 GetThreadCount() const;

    // The logical cores minus one, between 1 and MaxThreadCount.
    static int32 GetDefaultThreadCount();

private:
    void RunThread(int32 Index);

    // Waits for a job. Returns an empty function when the thread has to stop.
    PFunction<void()> TakeJob();

    std::mutex Mutex;
    std::condition_variable JobAdded;

    // The jobs before NextJob have been taken.
    PArray<PFunction<void()>> Jobs;
    int32 NextJob = 0;
    bool bStopping = false;

    PArray<std::thread> Threads;
};
