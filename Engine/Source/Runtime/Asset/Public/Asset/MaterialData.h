#pragma once

#include "Asset/AssetReference.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Name.h"
#include "Core/Result.h"

struct PMaterialValue
{
    // Of a parameter of the surface.
    PString Name;

    // One number for each component of the parameter, or one for all of them. Empty for a texture.
    PArray<double> Components;

    // The asset for a texture parameter.
    PAssetReference Texture;
};

// What a material file holds.
struct PMaterialData
{
    static constexpr const char* FileExtension = ".pmaterial";
    static constexpr int32 FileVersion = 1;

    // Of the cache.
    static constexpr uint32 FormatVersion = 1;
    static constexpr const char* CacheExtension = ".pmat";
    inline static const PName TypeName = "Material";

    // The virtual path of the surface shader.
    PString Surface;

    // The other parameters have their defaults in HLSL.
    PArray<PMaterialValue> Values;

    // The material file.
    PJsonValue ToJson() const;
    static PResult<PMaterialData> FromJson(const PJsonValue& Json);

    // The file of the cache: the header of cache files, then the values.
    PArray<uint8> Serialize() const;

    // Does not look at the checksum. PAssetImportManager::ReadCache() does.
    static PResult<PMaterialData> Deserialize(const PArray<uint8>& Bytes);
};
