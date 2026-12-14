#include "Core/Misc/Hash.h"

#include <bit>
#include <cstring>

namespace
{
// The finalizer of SplitMix64.
uint64 Mix(uint64 Value)
{
    Value = (Value ^ (Value >> 30)) * 0xBF58476D1CE4E5B9;
    Value = (Value ^ (Value >> 27)) * 0x94D049BB133111EB;
    return Value ^ (Value >> 31);
}

// Another Word always gives another hash, so one damaged word is always noticed.
uint64 AddWord(uint64 Hash, uint64 Word)
{
    return std::rotl(Hash ^ (Word * 0x9E3779B185EBCA87), 31) * 0xC2B2AE3D27D4EB4F;
}

uint64 ReadWord(const uint8* Bytes)
{
    uint64 Word = 0;
    std::memcpy(&Word, Bytes, sizeof(Word));
    return Word;
}
}

uint64 PHash::HashBytes(const void* Data, uint64 Size)
{
    const uint8* Bytes = static_cast<const uint8*>(Data);
    uint64 Hash = Size;

    // Each word waits for the multiplication of the one before it. The CPU can do four independent ones at once.
    constexpr uint64 BlockSize = 4 * sizeof(uint64);
    if (Size >= BlockSize)
    {
        uint64 Lanes[4] = {1, 2, 3, 4};
        for (; Size >= BlockSize; Size -= BlockSize, Bytes += BlockSize)
        {
            Lanes[0] = AddWord(Lanes[0], ReadWord(Bytes));
            Lanes[1] = AddWord(Lanes[1], ReadWord(Bytes + 8));
            Lanes[2] = AddWord(Lanes[2], ReadWord(Bytes + 16));
            Lanes[3] = AddWord(Lanes[3], ReadWord(Bytes + 24));
        }
        for (const uint64 Lane : Lanes)
        {
            Hash = AddWord(Hash, Lane);
        }
    }

    for (; Size >= sizeof(uint64); Size -= sizeof(uint64), Bytes += sizeof(uint64))
    {
        Hash = AddWord(Hash, ReadWord(Bytes));
    }
    if (Size > 0)
    {
        uint64 Word = 0;
        std::memcpy(&Word, Bytes, Size);
        Hash = AddWord(Hash, Word);
    }
    return Mix(Hash);
}

uint64 PHash::Combine(uint64 Seed, uint64 Value)
{
    return Mix(Mix(Seed + 0x9E3779B97F4A7C15) ^ Value);
}
