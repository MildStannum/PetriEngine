#pragma once

#include "Scene/Entity.h"

class PScene;

// The entity that the panels of the editor show, or none.
class PEditorSelection
{
public:
    // Invalid if none is selected or the selected one was destroyed.
    PEntityHandle Get(const PScene& Scene) const;

    // An invalid handle selects none.
    void Set(PEntityHandle InEntity);

private:
    PEntityHandle Entity;
};
