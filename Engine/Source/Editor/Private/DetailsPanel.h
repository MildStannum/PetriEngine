#pragma once

#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Vector.h"
#include "Scene/Entity.h"

class PEditorActions;
class PEditorSelection;
class PEngine;

// The name, the transform and the components of the selected entity.
class PDetailsPanel
{
public:
    static constexpr const char* Title = "Details";

    // bOpen becomes false when the window is closed.
    void Draw(PEngine& Engine, const PEditorSelection& Selection, PEditorActions& Actions, bool& bOpen);

private:
    // The angles of a rotation as they were edited. Angles from the quaternion can jump to others of the same rotation.
    struct PEditedRotation
    {
        // IndexNone for the transform.
        int32 TypeIndex = IndexNone;
        int32 FieldIndex = IndexNone;
        PVector3 Degrees;

        // What Degrees gave. The angles are old once the rotation of the entity is another one.
        PQuaternion Rotation;
    };

    void DrawName(PEngine& Engine, PEditorActions& Actions);
    void DrawTransform(PEngine& Engine, PEditorActions& Actions);

    // Returns false if the component should be removed.
    bool DrawComponent(PEngine& Engine, PEditorActions& Actions, int32 TypeIndex);
    void DrawField(PEngine& Engine, PEditorActions& Actions, int32 TypeIndex, int32 FieldIndex);
    void DrawMaterials(PEngine& Engine, PEditorActions& Actions, int32 TypeIndex, int32 FieldIndex);
    void DrawAddComponent(PEngine& Engine, PEditorActions& Actions);

    // Returns true if the rotation changed. FieldIndex and TypeIndex are the ones of PEditedRotation.
    bool DrawRotation(const char* Label, int32 TypeIndex, int32 FieldIndex, PQuaternion& Rotation);

    // The one that is drawn.
    PEntityHandle Entity;

    // Of Entity.
    PArray<PEditedRotation> Rotations;
};
