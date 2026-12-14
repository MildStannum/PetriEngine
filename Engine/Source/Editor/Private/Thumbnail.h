#pragma once

#include "Core/CoreTypes.h"
#include "RHI/Texture.h"

struct PThumbnail
{
    // Invalid without a picture. The size is of the part that has the picture, from the top left corner.
    PTextureHandle Texture;
    int32 Width = 0;
    int32 Height = 0;
};
