#include "Core/Math/Frustum.h"

#include "Math/Simd.h"

PFrustum::PFrustum(const PMatrix& WorldToClip, bool bDepthClip)
{
    // A point is in the view where X, Y and W - Z are between -W and W, and Z is at least 0. A plane is the sum or the
    // difference of two columns.
    const auto Column = [&WorldToClip](int32 Index)
    {
        return PVector4{
            WorldToClip.M[0][Index], WorldToClip.M[1][Index], WorldToClip.M[2][Index], WorldToClip.M[3][Index]};
    };
    const PVector4 X = Column(0);
    const PVector4 Y = Column(1);
    const PVector4 Z = Column(2);
    const PVector4 W = Column(3);
    const PVector4 Empty = {0.0f, 0.0f, 0.0f, 1.0f};
    const PVector4 AllPlanes[8] = {W + X, W - X, W + Y, W - Y, W - Z, Z, Empty, Empty};
    GroupCount = bDepthClip ? 2 : 1;
    for (int32 Group = 0; Group < 2; ++Group)
    {
        const PVector4* Group4 = &AllPlanes[Group * 4];
        Planes[Group][0] = {Group4[0].X, Group4[1].X, Group4[2].X, Group4[3].X};
        Planes[Group][1] = {Group4[0].Y, Group4[1].Y, Group4[2].Y, Group4[3].Y};
        Planes[Group][2] = {Group4[0].Z, Group4[1].Z, Group4[2].Z, Group4[3].Z};
        Planes[Group][3] = {Group4[0].W, Group4[1].W, Group4[2].W, Group4[3].W};
    }
}

int32 PFrustum::Cull(const PBoundingBox* Boxes, int32 Count, uint8* Visible) const
{
    using namespace DirectX;
    XMVECTOR PlaneX[2];
    XMVECTOR PlaneY[2];
    XMVECTOR PlaneZ[2];
    XMVECTOR PlaneW[2];
    XMVECTOR AbsX[2];
    XMVECTOR AbsY[2];
    XMVECTOR AbsZ[2];
    for (int32 Group = 0; Group < GroupCount; ++Group)
    {
        PlaneX[Group] = PSimd::Load(Planes[Group][0]);
        PlaneY[Group] = PSimd::Load(Planes[Group][1]);
        PlaneZ[Group] = PSimd::Load(Planes[Group][2]);
        PlaneW[Group] = PSimd::Load(Planes[Group][3]);
        AbsX[Group] = XMVectorAbs(PlaneX[Group]);
        AbsY[Group] = XMVectorAbs(PlaneY[Group]);
        AbsZ[Group] = XMVectorAbs(PlaneZ[Group]);
    }

    int32 CulledCount = 0;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const PBoundingBox& Box = Boxes[Index];
        bool bVisible = true;
        if (Box.Extent.X >= 0.0f)
        {
            const XMVECTOR CenterX = XMVectorReplicate(Box.Center.X);
            const XMVECTOR CenterY = XMVectorReplicate(Box.Center.Y);
            const XMVECTOR CenterZ = XMVectorReplicate(Box.Center.Z);
            const XMVECTOR ExtentX = XMVectorReplicate(Box.Extent.X);
            const XMVECTOR ExtentY = XMVectorReplicate(Box.Extent.Y);
            const XMVECTOR ExtentZ = XMVectorReplicate(Box.Extent.Z);
            for (int32 Group = 0; Group < GroupCount && bVisible; ++Group)
            {
                // The distance of the center from each plane, plus how far the box reaches towards it.
                XMVECTOR Distance = XMVectorMultiplyAdd(PlaneX[Group], CenterX, PlaneW[Group]);
                Distance = XMVectorMultiplyAdd(PlaneY[Group], CenterY, Distance);
                Distance = XMVectorMultiplyAdd(PlaneZ[Group], CenterZ, Distance);
                Distance = XMVectorMultiplyAdd(AbsX[Group], ExtentX, Distance);
                Distance = XMVectorMultiplyAdd(AbsY[Group], ExtentY, Distance);
                Distance = XMVectorMultiplyAdd(AbsZ[Group], ExtentZ, Distance);
                bVisible = XMVector4GreaterOrEqual(Distance, XMVectorZero());
            }
        }
        Visible[Index] = bVisible ? 1 : 0;
        CulledCount += bVisible ? 0 : 1;
    }
    return CulledCount;
}
