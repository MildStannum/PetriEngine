#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/BinaryStream.h"

// The start of every file in the asset cache.
struct PAssetCacheHeader
{
    char Type[4] = {};
    uint32 Version = 0;

    // Of everything after the header.
    uint64 Hash = 0;
};
static_assert(sizeof(PAssetCacheHeader) == 16);

class PAssetCacheFile
{
public:
    // Type has four characters. Write the body to the result.
    static PBinaryWriter Begin(const char* Type, uint32 Version);

    // Fills in the hash and returns the file.
    static PArray<uint8> Finish(PBinaryWriter&& Writer);

    // False if the hash of the body differs.
    static bool IsIntact(const PArray<uint8>& Bytes);

    // Does not look at the hash.
    static bool HasType(const PArray<uint8>& Bytes, const char* Type, uint32 Version);

    // The file must have a header.
    static PBinaryReader ReadBody(const PArray<uint8>& Bytes);
};
