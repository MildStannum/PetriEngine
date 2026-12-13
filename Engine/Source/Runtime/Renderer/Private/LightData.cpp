#include "Renderer/LightData.h"

#include "Core/Math/LinearColor.h"
#include "Core/Math/Math.h"
#include "Core/Math/Matrix.h"
#include "Scene/Light.h"

namespace
{
PVector3 Scale(const PLinearColor& Color, float Brightness)
{
    return PVector3(Color.R, Color.G, Color.B) * Brightness;
}

PVector3 GetDirection(const PMatrix& LightToWorld)
{
    return LightToWorld.TransformDirection(PVector3::Forward).GetNormalized();
}
}

PLightData PLightData::Make(const PDirectionalLightComponent& Light, const PMatrix& LightToWorld)
{
    PLightData Data;
    Data.Direction = GetDirection(LightToWorld);
    Data.Type = PLightType::Directional;
    Data.Color = Scale(Light.Color, Light.Illuminance);
    return Data;
}

PLightData PLightData::Make(const PPointLightComponent& Light, const PMatrix& LightToWorld)
{
    PLightData Data;
    Data.Position = LightToWorld.GetTranslation();
    Data.InverseRange = 1.0f / Light.Range;
    Data.Type = PLightType::Point;
    Data.Color = Scale(Light.Color, Light.Intensity);
    return Data;
}

PLightData PLightData::Make(const PSpotLightComponent& Light, const PMatrix& LightToWorld)
{
    PLightData Data;
    Data.Position = LightToWorld.GetTranslation();
    Data.InverseRange = 1.0f / Light.Range;
    Data.Direction = GetDirection(LightToWorld);
    Data.Type = PLightType::Spot;
    Data.Color = Scale(Light.Color, Light.Intensity);

    // An inner angle that is not smaller than the outer one gives a hard edge at the outer one.
    constexpr float MinDifference = 1.0e-4f;
    const float OuterCosine = PMath::Cos(PMath::Clamp(Light.OuterAngle, 0.0f, PMath::Pi));
    const float InnerCosine = PMath::Cos(PMath::Clamp(Light.InnerAngle, 0.0f, PMath::Pi));
    Data.SpotScale = 1.0f / PMath::Max(InnerCosine - OuterCosine, MinDifference);
    Data.SpotOffset = -OuterCosine * Data.SpotScale;
    return Data;
}
