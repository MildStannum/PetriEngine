#include "Scene/SceneComponents.h"

#include "Asset/MeshData.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/MeshComponent.h"

void PSceneComponents::Register()
{
    PComponentRegistry::Register<PCameraComponent>("Camera")
        .Field("VerticalFov", &PCameraComponent::VerticalFov)
        .Field("NearPlane", &PCameraComponent::NearPlane);
    PComponentRegistry::Register<PMeshComponent>("Mesh")
        .AssetField("Mesh", &PMeshComponent::Mesh, PMeshData::TypeName)
        .Field("Materials", &PMeshComponent::Materials);
}
