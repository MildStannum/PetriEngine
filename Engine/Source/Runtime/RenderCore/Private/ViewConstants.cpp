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
    Constants.CameraPosition = ViewToWorld.GetTranslation();
    Constants.NearPlane = InNearPlane;
    Constants.ViewSize = InViewSize;
    Constants.InverseViewSize = PVector2::One / InViewSize;
    Constants.Exposure = InExposure;
    return Constants;
}
