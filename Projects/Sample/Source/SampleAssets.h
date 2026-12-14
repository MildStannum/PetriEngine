#pragma once

#include "Core/Misc/Guid.h"

// Assets that PSampleApplication makes and that more than one file uses.
struct PSampleAssets
{
    // A cube of 60 cm with the slots "Sides" and "Caps".
    static constexpr PGuid BoxMesh = {0x2c75e0a94b1d4f86, 0xb0e3476da8925c1f};
    static constexpr PGuid GrayMaterial = {0xd679ec2cf9d74062, 0x8036a9682a8fa486};
};
