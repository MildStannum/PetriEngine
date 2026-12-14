#pragma once

#include "Scene/Entity.h"

class PAssetImportManager;
class PAssetRegistry;
class PScene;
struct PGuid;

// Places model assets in a scene.
class PModelSpawner
{
public:
    // Creates one entity named after the model under Parent, and an entity for every node below it.
    // The entity of the model plays the first animation of the model.
    // The entities do not follow later changes of the model.
    // Returns the entity of the model. Logs an error and returns an invalid handle if the asset is not a model
    // or has no usable cache.
    static PEntityHandle Spawn(
        PScene& Scene,
        const PAssetRegistry& Registry,
        const PAssetImportManager& ImportManager,
        const PGuid& Model,
        PEntityHandle Parent = PEntityHandle());
};
