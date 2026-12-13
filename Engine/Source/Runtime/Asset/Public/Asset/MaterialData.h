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

enum class PBlendMode : uint8
{
    Opaque,

    // Pixels whose opacity is below the cutoff are not drawn.
    Masked,

    // Drawn over the others, as much as the opacity says.
    Translucent,
};

// What a material file holds.
struct PMaterialData
{
    static constexpr const char* FileExtension = ".pmaterial";
    static constexpr int32 FileVersion = 1;

    // Of the cache.
    static constexpr uint32 FormatVersion = 4;
    static constexpr const char* CacheExtension = ".pmat";
    inline static const PName TypeName = "Material";
    static constexpr const char* DefaultShadingModel = "Default";
    static constexpr float DefaultAlphaCutoff = 0.5f;

    // In the order of PBlendMode.
    static constexpr const char* BlendModeNames[] = {"Opaque", "Masked", "Translucent"};

    // The virtual path of the surface shader.
    PString Surface;

    // The other parameters have their defaults in HLSL.
    PArray<PMaterialValue> Values;

    // The name of a registered shading model. The file can leave the default out.
    PString ShadingModel = DefaultShadingModel;

    // The file can leave out both defaults.
    PBlendMode BlendMode = PBlendMode::Opaque;

    // For PBlendMode::Masked. The file has it only with that blend mode.
    float AlphaCutoff = DefaultAlphaCutoff;

    // Also draws the back faces, with their normals turned around. The file has it only if it is true.
    bool bTwoSided = false;

    // The material file. An unknown blend mode becomes Opaque with a warning, which names the file with LogName.
    PJsonValue ToJson() const;
    static PResult<PMaterialData> FromJson(const PJsonValue& Json, const PString& LogName);

    // The file of the cache: the header of cache files, then the values.
    PArray<uint8> Serialize() const;

    // Does not look at the checksum. PAssetImportManager::ReadCache() does.
    static PResult<PMaterialData> Deserialize(const PArray<uint8>& Bytes);
};
