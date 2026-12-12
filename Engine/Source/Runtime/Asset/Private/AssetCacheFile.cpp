#include "AssetCacheFile.h"

#include "Core/Assert.h"
#include "Core/Misc/Hash.h"

#include <cstddef>
#include <cstring>
#include <utility>

namespace
{
constexpr int32 HeaderSize = sizeof(PAssetCacheHeader);

uint64 HashBody(const PArray<uint8>& Bytes)
{
    return PHash::HashBytes(Bytes.GetData() + HeaderSize, static_cast<uint64>(Bytes.Num() - HeaderSize));
}

bool ReadHeader(const PArray<uint8>& Bytes, PAssetCacheHeader& OutHeader)
{
    return PBinaryReader(Bytes.GetData(), Bytes.Num()).ReadValue(OutHeader);
}
}

PBinaryWriter PAssetCacheFile::Begin(const char* Type, uint32 Version)
{
    PAssetCacheHeader Header;
    std::memcpy(Header.Type, Type, sizeof(Header.Type));
    Header.Version = Version;
    PBinaryWriter Writer;
    Writer.WriteValue(Header);
    return Writer;
}

PArray<uint8> PAssetCacheFile::Finish(PBinaryWriter&& Writer)
{
    const uint64 Hash = HashBody(Writer.Bytes);
    std::memcpy(Writer.Bytes.GetData() + offsetof(PAssetCacheHeader, Hash), &Hash, sizeof(Hash));
    return std::move(Writer.Bytes);
}

bool PAssetCacheFile::IsIntact(const PArray<uint8>& Bytes)
{
    PAssetCacheHeader Header;
    return ReadHeader(Bytes, Header) && Header.Hash == HashBody(Bytes);
}

bool PAssetCacheFile::HasType(const PArray<uint8>& Bytes, const char* Type, uint32 Version)
{
    PAssetCacheHeader Header;
    return ReadHeader(Bytes, Header) && std::memcmp(Header.Type, Type, sizeof(Header.Type)) == 0 &&
           Header.Version == Version;
}

PBinaryReader PAssetCacheFile::ReadBody(const PArray<uint8>& Bytes)
{
    PE_ASSERT(Bytes.Num() >= HeaderSize);
    return PBinaryReader(Bytes.GetData() + HeaderSize, Bytes.Num() - HeaderSize);
}
