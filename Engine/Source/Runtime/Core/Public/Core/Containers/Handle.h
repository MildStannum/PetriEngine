#pragma once

#include "Core/CoreTypes.h"
#include "Core/Misc/Hash.h"

// Refers to an item in a PHandlePool<T>.
template <typename T>
struct PHandle
{
    static constexpr uint32 InvalidIndex = 0xFFFFFFFF;

    uint32 Index = InvalidIndex;
    uint32 Generation = 0;

    // Only tells that the handle was assigned. Ask the pool whether the item still exists.
    bool IsValid() const
    {
        return Index != InvalidIndex;
    }

    uint64 GetHash() const
    {
        return PHash::Combine(Index, Generation);
    }

    friend bool operator==(PHandle, PHandle) = default;
};
