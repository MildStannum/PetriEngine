#include "RenderCore/ViewConstants.h"

PViewConstants PViewConstants::Make(
    const PMatrix& ViewToWorld,
    const PMatrix& InViewToClip,
    const PVector2& InViewSize,
    float InNearPlane,
    float InExposure)
{
    PViewConstants Constants;
    Constants.WorldToView = PMatrix::MakeView(ViewToWorld);
    Constants.ViewToClip = InViewToClip;
    Constants.WorldToClip = Constants.WorldToView * Constants.ViewToClip;
    Constants.ClipToWorld = Constants.WorldToClip.GetInverse();
    Constants.PrevWorldToClip = Constants.WorldToClip;
    Constants.CameraPosition = ViewToWorld.GetTranslation();
    Constants.NearPlane = InNearPlane;
    Constants.ViewSize = InViewSize;
    Constants.InverseViewSize = PVector2::One / InViewSize;
    Constants.Exposure = InExposure;
    return Constants;
}

void PViewConstants::AddJitter(const PVector2& Pixels)
{
    if (Pixels == PVector2::Zero)
    {
        return;
    }
    Jitter = {2.0f * Pixels.X * InverseViewSize.X, -2.0f * Pixels.Y * InverseViewSize.Y};
    for (float(&Row)[4] : ViewToClip.M)
    {
        Row[0] += Jitter.X * Row[3];
        Row[1] += Jitter.Y * Row[3];
    }
    WorldToClip = WorldToView * ViewToClip;
    ClipToWorld = WorldToClip.GetInverse();
}
