#include "EditorSelection.h"

#include "Scene/Scene.h"

PEntityHandle PEditorSelection::Get(const PScene& Scene) const
{
    return Scene.IsAlive(Entity) ? Entity : PEntityHandle();
}

void PEditorSelection::Set(PEntityHandle InEntity)
{
    Entity = InEntity;
}
