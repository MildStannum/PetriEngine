#pragma once

#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "Scene/Entity.h"

class PEngine;
struct PTransform;

// Every change that the editor makes to the scene. Panels do not change the scene in any other way.
// The scene counts as modified after a change that a scene file would have.
class PEditorActions
{
public:
    // False under a transient entity, because scene files would not have the new one.
    bool CanCreateEntity(PEngine& Engine, PEntityHandle Parent) const;

    // An invalid Parent makes a root entity.
    PEntityHandle CreateEntity(PEngine& Engine, PEntityHandle Parent);

    // False for the camera that draws the view, and for its ancestors.
    bool CanDestroyEntity(PEngine& Engine, PEntityHandle Entity) const;
    void DestroyEntity(PEngine& Engine, PEntityHandle Entity);

    // False for a transient entity.
    bool CanDuplicateEntity(PEngine& Engine, PEntityHandle Entity) const;

    // With its descendants and components, under the same parent. Returns the new entity.
    PEntityHandle DuplicateEntity(PEngine& Engine, PEntityHandle Entity);

    void SetName(PEngine& Engine, PEntityHandle Entity, PStringView Name);

    // False if the new parent is the entity or one of its descendants, and if scene files would lose the entity because
    // only the new parent is transient.
    bool CanSetParent(PEngine& Engine, PEntityHandle Entity, PEntityHandle NewParent) const;
    void SetParent(PEngine& Engine, PEntityHandle Entity, PEntityHandle NewParent);
    void SetTransform(PEngine& Engine, PEntityHandle Entity, const PTransform& Transform);

    void AddComponent(PEngine& Engine, PEntityHandle Entity, int32 TypeIndex);

    // False for the camera component that draws the view.
    bool CanRemoveComponent(PEngine& Engine, PEntityHandle Entity, int32 TypeIndex) const;
    void RemoveComponent(PEngine& Engine, PEntityHandle Entity, int32 TypeIndex);

    // Value points to a value of the type of the field. FieldIndex is an index of PComponentRegistry::GetFields().
    void SetField(PEngine& Engine, PEntityHandle Entity, int32 TypeIndex, int32 FieldIndex, const void* Value);

    // The changes between them are one edit, such as the drag of a value. They do nothing yet.
    // EndEdit() does not come if nothing changed or the widget went away during the edit.
    void BeginEdit();
    void EndEdit();
};
