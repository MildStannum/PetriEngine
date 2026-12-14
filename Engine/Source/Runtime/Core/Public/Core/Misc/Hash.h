#pragma once

#include "Core/CoreTypes.h"

// 64-bit hashes for the keys of hash maps and to notice damaged files. Not safe against attacks. The caches on disk
// keep them, so when the values change, raise the version of the import records and PShaderCache::FormatVersion.
class PHash
{
public:
    static uint64 HashBytes(const void* Data, uint64 Size);

    // The order of the values matters.
    static uint64 Combine(uint64 Seed, uint64 Value);
};
