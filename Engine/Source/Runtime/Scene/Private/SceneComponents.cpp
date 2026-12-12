#include "Scene/SceneComponents.h"

#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"

void PSceneComponents::Register()
{
    PComponentRegistry::Register<PCameraComponent>("Camera");
}
