#pragma once

#include "Core/CoreTypes.h"

// 64-bit hashes for the keys of hash maps. Not for files, the values may change between versions.
class PHash
{
public:
    static uint64 HashBytes(const void* Data, uint64 Size);

    // The order of the values matters.
    static uint64 Combine(uint64 Seed, uint64 Value);
};
