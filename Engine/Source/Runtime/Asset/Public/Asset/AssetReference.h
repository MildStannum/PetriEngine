#pragma once

#include "Core/Containers/String.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Json.h"
#include "Core/Result.h"

class PBinaryReader;
class PBinaryWriter;

// How a file refers to an asset. PAssetRegistry::Resolve() finds the asset.
struct PAssetReference
{
    PGuid Guid;

    // For people, and for an asset that has another GUID now.
    PString Path;

    // An object with "Guid" and "Path".
    PJsonValue ToJson() const;

    // Fails if "Guid" is not a GUID.
    static PResult<PAssetReference> FromJson(const PJsonValue& Json);

    // For cache files.
    void Write(PBinaryWriter& Writer) const;
    bool Read(PBinaryReader& Reader);
};
