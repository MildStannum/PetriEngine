#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Containers/String.h"
#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Json.h"
#include "Scene/Entity.h"

class PEngine;

// The edits that can be undone and redone. Each holds only what it changed. Those during play are not kept, and do not
// count as changes of the scene, because it goes back when the play stops.
// The scene counts as modified after an edit, an undo or a redo that a scene file would show.
class PEditorHistory
{
public:
    struct PStepResult
    {
        // The entity of the edit. Invalid if it was destroyed or nothing was done.
        PEntityHandle Entity;

        // True if entities were made or destroyed. Entities that are made again have new handles.
        bool bEntitiesChanged = false;
    };

    // Call before a change of the name, the transform or the components of the entity. The changes of one entity until
    // CloseEdit() are one edit, with the name of the first.
    void OpenEdit(PEngine& Engine, PEntityHandle Entity, PStringView Name);

    // Adds the open edit to the list if it changed something. The functions below do this first.
    void CloseEdit(PEngine& Engine);

    // Call after the entity was made.
    void AddCreated(PEngine& Engine, PEntityHandle Entity, PStringView Name);

    // False for the view camera of the project, which knows it by its handle, and for its ancestors.
    static bool CanDestroy(PEngine& Engine, PEntityHandle Entity);
    void Destroy(PEngine& Engine, PEntityHandle Entity, PStringView Name);

    // The entity becomes the last child.
    void SetParent(PEngine& Engine, PEntityHandle Entity, PEntityHandle NewParent, PStringView Name);

    // Null if there is none.
    const PString* GetUndoName() const;
    const PString* GetRedoName() const;

    // These drop an edit that the scene does not fit any more, because other code destroyed or moved entities.
    PStepResult Undo(PEngine& Engine);
    PStepResult Redo(PEngine& Engine);

    void Clear();

private:
    enum class PEditType : uint8
    {
        Values,
        Parent,
        Create,
        Destroy,
    };

    struct PPlace
    {
        // A number of an entity, or IndexNone for none.
        int32 Parent = IndexNone;

        // Among the children of the parent.
        int32 Index = 0;

        friend bool operator==(const PPlace&, const PPlace&) = default;
    };

    struct PEdit
    {
        PEditType Type = PEditType::Values;
        PString Name;

        // A number.
        int32 Entity = IndexNone;

        // Values only. See PSceneFile::WriteEntity().
        PJsonValue Before;
        PJsonValue After;

        // Parent only.
        PPlace OldPlace;
        PPlace NewPlace;

        // Create and Destroy only, while the entity does not exist. Numbers has an item for each entity of the tree,
        // which is IndexNone if the entity has no number.
        PJsonValue Tree;
        PPlace TreePlace;
        PArray<int32> Numbers;
    };

    void Add(PEdit Edit);
    PStepResult Step(PEngine& Engine, PArray<PEdit>& From, PArray<PEdit>& To, bool bForward);

    // These return false and change nothing if the scene does not fit.
    bool Apply(PEngine& Engine, PEdit& Edit, bool bForward);
    bool ApplyValues(PEngine& Engine, const PEdit& Edit, bool bForward) const;
    bool ApplyPlace(PEngine& Engine, int32 Number, const PPlace& Place) const;
    bool CreateTree(PEngine& Engine, PEdit& Edit);
    bool DestroyTree(PEngine& Engine, PEdit& Edit);

    int32 FindOrAddNumber(PEntityHandle Entity);
    PEntityHandle GetEntity(int32 Number) const;
    PPlace GetPlace(PEngine& Engine, PEntityHandle Entity);

    // The last one is the next to undo or redo.
    PArray<PEdit> Undos;
    PArray<PEdit> Redos;

    // Not in the list yet.
    PEdit Open;
    bool bOpen = false;

    // Edits know entities by numbers, because an entity that is made again has another handle. A number is an index of
    // Entities.
    PArray<PEntityHandle> Entities;
    PMap<PEntityHandle, int32> EntityNumbers;
};
