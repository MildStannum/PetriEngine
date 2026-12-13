#include "EditorActions.h"

#include "Core/Assert.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/Math/LinearColor.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Transform.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Guid.h"
#include "Launch/Engine.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/MeshComponent.h"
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

void MarkModified(PEngine& Engine, PEntityHandle Entity)
{
    if (!Engine.GetScene().IsTransient(Entity))
    {
        Engine.MarkSceneModified();
    }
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
    MarkModified(Engine, Entity);
    return Entity;
}

bool PEditorActions::CanDestroyEntity(PEngine& Engine, PEntityHandle Entity) const
{
    const PScene& Scene = Engine.GetScene();
    const PEntityHandle Camera = Engine.GetViewCamera();
    return !Scene.IsAlive(Camera) || (Camera != Entity && !Scene.IsDescendantOf(Camera, Entity));
}

void PEditorActions::DestroyEntity(PEngine& Engine, PEntityHandle Entity)
{
    PE_ASSERT(CanDestroyEntity(Engine, Entity));
    MarkModified(Engine, Entity);
    Engine.GetScene().DestroyEntity(Entity);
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
    MarkModified(Engine, Entity);
    return Roots.GetValue()[0];
}

void PEditorActions::SetName(PEngine& Engine, PEntityHandle Entity, PStringView Name)
{
    Engine.GetScene().SetName(Entity, Name);
    MarkModified(Engine, Entity);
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
    Engine.GetScene().SetParent(Entity, NewParent);
    MarkModified(Engine, Entity);
}

void PEditorActions::SetTransform(PEngine& Engine, PEntityHandle Entity, const PTransform& Transform)
{
    Engine.GetScene().SetTransform(Entity, Transform);
    MarkModified(Engine, Entity);
}

void PEditorActions::AddComponent(PEngine& Engine, PEntityHandle Entity, int32 TypeIndex)
{
    Engine.GetScene().AddComponent(Entity, TypeIndex);
    MarkModified(Engine, Entity);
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
    Engine.GetScene().RemoveComponent(Entity, TypeIndex);
    MarkModified(Engine, Entity);
}

void PEditorActions::SetField(
    PEngine& Engine, PEntityHandle Entity, int32 TypeIndex, int32 FieldIndex, const void* Value)
{
    const PComponentField& Field = PComponentRegistry::GetFields(TypeIndex)[FieldIndex];
    auto* Component = static_cast<uint8*>(Engine.GetScene().FindComponent(Entity, TypeIndex));
    PE_ASSERT(Component);
    AssignField(Field.Type, Component + Field.Offset, Value);
    MarkModified(Engine, Entity);
}

void PEditorActions::BeginEdit()
{
}

void PEditorActions::EndEdit()
{
}
