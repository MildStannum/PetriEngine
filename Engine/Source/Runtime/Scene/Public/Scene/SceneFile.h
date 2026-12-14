#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"
#include "Scene/Entity.h"

class PAssetRegistry;
class PScene;

// Entities as JSON: names, transforms, the tree, and the registered fields of components.
class PSceneFile
{
public:
    static constexpr int32 Version = 1;
    static constexpr const char* Extension = ".pscene";

    // The entities of Roots and their descendants, in the order of Roots. No root may be a descendant of another.
    // Skips the transient ones, or writes them with their marks, which Read() sets again.
    static PJsonValue Write(
        const PScene& Scene,
        const PAssetRegistry& Registry,
        const PArray<PEntityHandle>& Roots,
        bool bWithTransient = false);

    // Adds the entities to the scene, the roots of the file under Parent. Returns the roots it made.
    // Makes no entity if it fails. Skips components and fields that are not registered, with a warning.
    static PResult<PArray<PEntityHandle>>
    Read(PScene& Scene, const PAssetRegistry& Registry, const PJsonValue& Json, PEntityHandle Parent = PEntityHandle());

    // The name, the transform and the components of one entity, also of a transient one.
    static PJsonValue WriteEntity(const PScene& Scene, const PAssetRegistry& Registry, PEntityHandle Entity);

    // Gives the entity what WriteEntity() wrote, and removes its other components. The members of a component that are
    // not registered keep their values.
    static void
    ApplyEntity(PScene& Scene, const PAssetRegistry& Registry, PEntityHandle Entity, const PJsonValue& Json);

    static PResult<void>
    Save(const PScene& Scene, const PAssetRegistry& Registry, const PArray<PEntityHandle>& Roots, const PPath& File);
    static PResult<PArray<PEntityHandle>>
    Load(PScene& Scene, const PAssetRegistry& Registry, const PPath& File, PEntityHandle Parent = PEntityHandle());
};
