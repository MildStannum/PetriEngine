#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/Misc/Guid.h"

struct PMaterialOverride
{
    // A slot of the mesh. Does nothing if the mesh has no such slot.
    PString Slot;

    // A material asset.
    PGuid Material;

    friend bool operator==(const PMaterialOverride&, const PMaterialOverride&) = default;
};

struct PMeshComponent
{
    // A mesh asset.
    PGuid Mesh;

    // Replaces the materials of the mesh. The first one for a slot counts.
    PArray<PMaterialOverride> Materials;
};
