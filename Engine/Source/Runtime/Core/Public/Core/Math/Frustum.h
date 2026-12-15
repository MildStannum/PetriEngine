#pragma once

#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Vector.h"

// An axis-aligned box. One with a negative Extent.X is in every view.
struct PBoundingBox
{
    PVector3 Center;
    PVector3 Extent;
};

// The planes of a view, from the matrix that it draws with.
class PFrustum
{
public:
    // Without depth clipping, the near and the far plane are left out.
    PFrustum(const PMatrix& WorldToClip, bool bDepthClip);

    // Sets Visible[Index] to 0 for the boxes outside the view and to 1 for the others. Returns the number of zeros.
    int32 Cull(const PBoundingBox* Boxes, int32 Count, uint8* Visible) const;

private:
    // Four planes in each group: their X, Y, Z and W. A plane of (0, 0, 0, 1) has nothing outside.
    PVector4 Planes[2][4];
    int32 GroupCount = 2;
};
