#include "EditorActions.h"

#include "Asset/AssetRegistry.h"
#include "Core/Assert.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/Math/LinearColor.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Transform.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Guid.h"
#include "EditorLog.h"
#include "Launch/Engine.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/MeshComponent.h"
#include "Scene/ModelSpawner.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"

namespace
{
template <typename T>
void Assign(void* Target, const void* Value)
{
    *static_cast<T*>(Target) = *static_cast<const T*>(Value);
}

void AssignField(PFieldType Type, void* Target, const void* Value)
{
    switch (Type)
    {
        case PFieldType::Bool:
            return Assign<bool>(Target, Value);
        case PFieldType::Int32:
            return Assign<int32>(Target, Value);
        case PFieldType::Float:
            return Assign<float>(Target, Value);
        case PFieldType::Vector2:
            return Assign<PVector2>(Target, Value);
        case PFieldType::Vector3:
            return Assign<PVector3>(Target, Value);
        case PFieldType::Vector4:
            return Assign<PVector4>(Target, Value);
        case PFieldType::Quaternion:
            return Assign<PQuaternion>(Target, Value);
        case PFieldType::Color:
            return Assign<PLinearColor>(Target, Value);
        case PFieldType::String:
            return Assign<PString>(Target, Value);
        case PFieldType::Asset:
            return Assign<PGuid>(Target, Value);
        case PFieldType::MaterialOverrides:
            return Assign<PArray<PMaterialOverride>>(Target, Value);
    }
}

// For the names of edits.
PString GetLabel(PEngine& Engine, PEntityHandle Entity)
{
    const PString& Name = Engine.GetScene().GetName(Entity);
    return Name.IsEmpty() ? "(unnamed)" : Name;
}
}

bool PEditorActions::CanCreateEntity(PEngine& Engine, PEntityHandle Parent) const
{
    return !Parent.IsValid() || !Engine.GetScene().IsTransient(Parent);
}

PEntityHandle PEditorActions::CreateEntity(PEngine& Engine, PEntityHandle Parent)
{
    PE_ASSERT(CanCreateEntity(Engine, Parent));
    const PEntityHandle Entity = Engine.GetScene().CreateEntity("Entity", Parent);
    History.AddCreated(Engine, Entity, PString::Format("Create {}", GetLabel(Engine, Entity)));
    return Entity;
}

PEntityHandle PEditorActions::PlaceModel(PEngine& Engine, const PGuid& Model, const PVector3& Position)
{
    const PResult<PEntityHandle> Entity = PModelSpawner::Spawn(
        Engine.GetScene(), Engine.GetAssetRegistry(), Engine.GetAssetImportManager(), Model);
    if (!Entity.IsOk())
    {
        PE_LOG(LogEditor, Error, "{}", Entity.GetError());
        return {};
    }
    AddPlaced(Engine, Entity.GetValue(), Position);
    return Entity.GetValue();
}

PEntityHandle PEditorActions::PlaceMesh(PEngine& Engine, const PGuid& Mesh, const PVector3& Position)
{
    const PAssetInfo* Info = Engine.GetAssetRegistry().Find(Mesh);
    const PEntityHandle Entity = Engine.GetScene().CreateEntity(Info ? Info->Name : "Mesh");
    Engine.GetScene().AddComponent<PMeshComponent>(Entity, {Mesh});
    AddPlaced(Engine, Entity, Position);
    return Entity;
}

bool PEditorActions::CanDestroyEntity(PEngine& Engine, PEntityHandle Entity) const
{
    return PEditorHistory::CanDestroy(Engine, Entity);
}

void PEditorActions::DestroyEntity(PEngine& Engine, PEntityHandle Entity)
{
    PE_ASSERT(CanDestroyEntity(Engine, Entity));
    History.Destroy(Engine, Entity, PString::Format("Delete {}", GetLabel(Engine, Entity)));
}

bool PEditorActions::CanDuplicateEntity(PEngine& Engine, PEntityHandle Entity) const
{
    return !Engine.GetScene().IsTransient(Entity);
}

PEntityHandle PEditorActions::DuplicateEntity(PEngine& Engine, PEntityHandle Entity)
{
    PE_ASSERT(CanDuplicateEntity(Engine, Entity));
    PScene& Scene = Engine.GetScene();
    const PAssetRegistry& Registry = Engine.GetAssetRegistry();
    const PJsonValue Json = PSceneFile::Write(Scene, Registry, {Entity});
    const PResult<PArray<PEntityHandle>> Roots = PSceneFile::Read(Scene, Registry, Json, Scene.GetParent(Entity));
    PE_ASSERT(Roots.IsOk());
    const PEntityHandle Copy = Roots.GetValue()[0];
    History.AddCreated(Engine, Copy, PString::Format("Duplicate {}", GetLabel(Engine, Entity)));
    return Copy;
}

void PEditorActions::SetName(PEngine& Engine, PEntityHandle Entity, PStringView Name)
{
    History.OpenEdit(Engine, Entity, PString::Format("Rename {}", GetLabel(Engine, Entity)));
    Engine.GetScene().SetName(Entity, Name);
}

bool PEditorActions::CanSetParent(PEngine& Engine, PEntityHandle Entity, PEntityHandle NewParent) const
{
    const PScene& Scene = Engine.GetScene();
    if (!Scene.IsAlive(Entity) || !NewParent.IsValid())
    {
        return Scene.IsAlive(Entity);
    }
    return NewParent != Entity && !Scene.IsDescendantOf(NewParent, Entity) &&
           (Scene.IsTransient(Entity) || !Scene.IsTransient(NewParent));
}

void PEditorActions::SetParent(PEngine& Engine, PEntityHandle Entity, PEntityHandle NewParent)
{
    PE_ASSERT(CanSetParent(Engine, Entity, NewParent));
    History.SetParent(Engine, Entity, NewParent, PString::Format("Change Parent of {}", GetLabel(Engine, Entity)));
}

void PEditorActions::SetTransform(PEngine& Engine, PEntityHandle Entity, const PTransform& Transform)
{
    const PTransform& Old = Engine.GetScene().GetTransform(Entity);
    const char* Verb = Transform.Translation != Old.Translation ? "Move"
                       : Transform.Rotation != Old.Rotation     ? "Rotate"
                                                                : "Scale";
    History.OpenEdit(Engine, Entity, PString::Format("{} {}", Verb, GetLabel(Engine, Entity)));
    Engine.GetScene().SetTransform(Entity, Transform);
}

void PEditorActions::AddComponent(PEngine& Engine, PEntityHandle Entity, int32 TypeIndex)
{
    const PString& Type = PComponentRegistry::GetName(TypeIndex).ToString();
    History.OpenEdit(Engine, Entity, PString::Format("Add {} to {}", Type, GetLabel(Engine, Entity)));
    Engine.GetScene().AddComponent(Entity, TypeIndex);
}

bool PEditorActions::CanRemoveComponent(PEngine& Engine, PEntityHandle Entity, int32 TypeIndex) const
{
    const PScene& Scene = Engine.GetScene();
    return Entity != Engine.GetViewCamera() ||
           Scene.FindComponent(Entity, TypeIndex) != Scene.FindComponent<PCameraComponent>(Entity);
}

void PEditorActions::RemoveComponent(PEngine& Engine, PEntityHandle Entity, int32 TypeIndex)
{
    PE_ASSERT(CanRemoveComponent(Engine, Entity, TypeIndex));
    const PString& Type = PComponentRegistry::GetName(TypeIndex).ToString();
    History.OpenEdit(Engine, Entity, PString::Format("Remove {} from {}", Type, GetLabel(Engine, Entity)));
    Engine.GetScene().RemoveComponent(Entity, TypeIndex);
}

void PEditorActions::SetField(
    PEngine& Engine, PEntityHandle Entity, int32 TypeIndex, int32 FieldIndex, const void* Value)
{
    const PComponentField& Field = PComponentRegistry::GetFields(TypeIndex)[FieldIndex];
    auto* Component = static_cast<uint8*>(Engine.GetScene().FindComponent(Entity, TypeIndex));
    PE_ASSERT(Component);
    History.OpenEdit(
        Engine, Entity, PString::Format("Change {} of {}", Field.Name.ToString(), GetLabel(Engine, Entity)));
    AssignField(Field.Type, Component + Field.Offset, Value);
}

PEditorHistory& PEditorActions::GetHistory()
{
    return History;
}

void PEditorActions::AddPlaced(PEngine& Engine, PEntityHandle Entity, const PVector3& Position)
{
    PTransform Transform;
    Transform.Translation = Position;
    Engine.GetScene().SetTransform(Entity, Transform);
    History.AddCreated(Engine, Entity, PString::Format("Place {}", GetLabel(Engine, Entity)));
}
