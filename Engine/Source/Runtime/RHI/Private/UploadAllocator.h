#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "RHI/Buffer.h"
#include "RHI/Device.h"

// Hands out pieces of upload memory for one frame. Pages are reused and never shrink.
class PUploadAllocator
{
public:
    explicit PUploadAllocator(PDevice& Device);

    // Size is at most PDevice::UploadPageSize.
    PUploadAllocation Allocate(uint64 Size, uint64 Alignment);

    // Call it only when the GPU no longer reads the pages.
    void Reset();

private:
    PDevice& Device;
    PArray<PBuffer> Pages;
    int32 PageIndex = 0;
    uint64 PageOffset = 0;
};
