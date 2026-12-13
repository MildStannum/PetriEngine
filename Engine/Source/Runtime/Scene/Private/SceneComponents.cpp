#include "Scene/SceneComponents.h"

#include "Asset/MeshData.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Light.h"
#include "Scene/MeshComponent.h"

void PSceneComponents::Register()
{
    PComponentRegistry::Register<PCameraComponent>("Camera")
        .Field("VerticalFov", &PCameraComponent::VerticalFov)
        .Field("NearPlane", &PCameraComponent::NearPlane)
        .Field("Ev100", &PCameraComponent::Ev100);
    PComponentRegistry::Register<PMeshComponent>("Mesh")
        .AssetField("Mesh", &PMeshComponent::Mesh, PMeshData::TypeName)
        .Field("Materials", &PMeshComponent::Materials);
    PComponentRegistry::Register<PDirectionalLightComponent>("DirectionalLight")
        .Field("Color", &PDirectionalLightComponent::Color)
        .Field("Illuminance", &PDirectionalLightComponent::Illuminance);
    PComponentRegistry::Register<PPointLightComponent>("PointLight")
        .Field("Color", &PPointLightComponent::Color)
        .Field("Intensity", &PPointLightComponent::Intensity)
        .Field("Range", &PPointLightComponent::Range);
    PComponentRegistry::Register<PSpotLightComponent>("SpotLight")
        .Field("Color", &PSpotLightComponent::Color)
        .Field("Intensity", &PSpotLightComponent::Intensity)
        .Field("Range", &PSpotLightComponent::Range)
        .Field("InnerAngle", &PSpotLightComponent::InnerAngle)
        .Field("OuterAngle", &PSpotLightComponent::OuterAngle);
    PComponentRegistry::Register<PAmbientLightComponent>("AmbientLight")
        .Field("Color", &PAmbientLightComponent::Color)
        .Field("Luminance", &PAmbientLightComponent::Luminance);
}
