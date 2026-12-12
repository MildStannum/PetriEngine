#include "Core/Misc/Hash.h"

namespace
{
// The finalizer of SplitMix64.
uint64 Mix(uint64 Value)
{
    Value = (Value ^ (Value >> 30)) * 0xBF58476D1CE4E5B9;
    Value = (Value ^ (Value >> 27)) * 0x94D049BB133111EB;
    return Value ^ (Value >> 31);
}
}

uint64 PHash::HashBytes(const void* Data, uint64 Size)
{
    // FNV-1a
    const uint8* Bytes = static_cast<const uint8*>(Data);
    uint64 Hash = 0xCBF29CE484222325;
    for (uint64 Index = 0; Index < Size; ++Index)
    {
        Hash = (Hash ^ Bytes[Index]) * 0x100000001B3;
    }
    return Mix(Hash);
}

uint64 PHash::Combine(uint64 Seed, uint64 Value)
{
    return Mix(Mix(Seed + 0x9E3779B97F4A7C15) ^ Value);
}
