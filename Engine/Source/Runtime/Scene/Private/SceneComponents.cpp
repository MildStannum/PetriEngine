#include "Scene/SceneComponents.h"

#include "Asset/AnimationData.h"
#include "Asset/MeshData.h"
#include "Asset/SkeletonData.h"
#include "Scene/AnimationComponent.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Light.h"
#include "Scene/MeshComponent.h"
#include "Scene/MorphComponent.h"
#include "Scene/SkeletonComponent.h"

namespace
{
PFieldDisplay MakePositive(const char* Unit, float Min = 0.0f)
{
    PFieldDisplay Display;
    Display.Min = Min;
    Display.Unit = Unit;
    return Display;
}

PFieldDisplay MakeUnit(const char* Unit)
{
    PFieldDisplay Display;
    Display.Unit = Unit;
    return Display;
}

PFieldDisplay MakeAngle(float MinDegrees, float MaxDegrees)
{
    PFieldDisplay Display;
    Display.Min = MinDegrees;
    Display.Max = MaxDegrees;
    Display.bAngle = true;
    return Display;
}
}

void PSceneComponents::Register()
{
    PComponentRegistry::Register<PCameraComponent>("Camera")
        .Field("VerticalFov", &PCameraComponent::VerticalFov, MakeAngle(1.0f, 170.0f))
        .Field("NearPlane", &PCameraComponent::NearPlane, MakePositive("cm", 0.01f))
        .Field("Ev100", &PCameraComponent::Ev100);
    PComponentRegistry::Register<PMeshComponent>("Mesh")
        .AssetField("Mesh", &PMeshComponent::Mesh, PMeshData::TypeName)
        .Field("Materials", &PMeshComponent::Materials);
    PComponentRegistry::Register<PSkeletonComponent>("Skeleton")
        .AssetField("Skeleton", &PSkeletonComponent::Skeleton, PSkeletonData::TypeName);
    PComponentRegistry::Register<PMorphComponent>("Morph");
    PComponentRegistry::Register<PAnimationComponent>("Animation")
        .AssetField("Clip", &PAnimationComponent::Clip, PAnimationData::TypeName)
        .Field("Time", &PAnimationComponent::Time, MakeUnit("s"))
        .Field("Speed", &PAnimationComponent::Speed)
        .Field("Loop", &PAnimationComponent::bLoop)
        .Field("Playing", &PAnimationComponent::bPlaying);
    PComponentRegistry::Register<PDirectionalLightComponent>("DirectionalLight")
        .Field("Color", &PDirectionalLightComponent::Color)
        .Field("Illuminance", &PDirectionalLightComponent::Illuminance, MakePositive("lux"));
    PComponentRegistry::Register<PPointLightComponent>("PointLight")
        .Field("Color", &PPointLightComponent::Color)
        .Field("Intensity", &PPointLightComponent::Intensity, MakePositive("cd"))
        .Field("Range", &PPointLightComponent::Range, MakePositive("cm"));
    PComponentRegistry::Register<PSpotLightComponent>("SpotLight")
        .Field("Color", &PSpotLightComponent::Color)
        .Field("Intensity", &PSpotLightComponent::Intensity, MakePositive("cd"))
        .Field("Range", &PSpotLightComponent::Range, MakePositive("cm"))
        .Field("InnerAngle", &PSpotLightComponent::InnerAngle, MakeAngle(0.0f, 180.0f))
        .Field("OuterAngle", &PSpotLightComponent::OuterAngle, MakeAngle(0.0f, 180.0f));
    PComponentRegistry::Register<PAmbientLightComponent>("AmbientLight")
        .Field("Color", &PAmbientLightComponent::Color)
        .Field("Luminance", &PAmbientLightComponent::Luminance, MakePositive("nit"));
}
