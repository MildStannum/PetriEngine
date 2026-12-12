#include "Scene/SceneComponents.h"

#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/MeshComponent.h"

void PSceneComponents::Register()
{
    PComponentRegistry::Register<PCameraComponent>("Camera");
    PComponentRegistry::Register<PMeshComponent>("Mesh");
}
