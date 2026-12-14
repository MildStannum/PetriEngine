#pragma once

#include "Core/Assert.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/HandlePool.h"
#include "Core/Containers/String.h"
#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Transform.h"
#include "Core/Memory/UniquePtr.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/ComponentStorage.h"
#include "Scene/Entity.h"

// Entities in one tree, a transform for each, and components in one array for each type.
// Not thread-safe. References returned by the scene are valid until an entity or a component is added or removed.
class PScene
{
public:
    PScene();
    ~PScene();

    PScene(const PScene&) = delete;
    PScene& operator=(const PScene&) = delete;

    // Replaces everything by a copy of Other, whose entities keep their handles. Those of entities that Other does not
    // have stay dead, also after more entities are made.
    void CopyFrom(const PScene& Other);

    // An invalid Parent makes a root entity. The new entity is the last child of its parent.
    PEntityHandle CreateEntity(PStringView Name, PEntityHandle Parent = PEntityHandle());

    // Also destroys the descendants and the components of all of them.
    void DestroyEntity(PEntityHandle Entity);
    bool IsAlive(PEntityHandle Entity) const;
    int32 GetEntityCount() const;

    // Names are for display and do not have to be unique.
    const PString& GetName(PEntityHandle Entity) const;
    void SetName(PEntityHandle Entity, PStringView Name);

    // Invalid for a root entity.
    PEntityHandle GetParent(PEntityHandle Entity) const;
    const PArray<PEntityHandle>& GetChildren(PEntityHandle Entity) const;
    const PArray<PEntityHandle>& GetRootEntities() const;

    // Keeps the local transform. An invalid NewParent makes the entity a root. NewParent must not be the entity or one
    // of its descendants. Index is the place among the other children of NewParent, and IndexNone is the last one.
    void SetParent(PEntityHandle Entity, PEntityHandle NewParent, int32 Index = IndexNone);
    bool IsDescendantOf(PEntityHandle Entity, PEntityHandle Ancestor) const;

    // For entities that code makes in every run, such as a camera. Scene files skip them and their descendants.
    void SetTransient(PEntityHandle Entity, bool bTransient);

    // True if the entity or one of its ancestors is transient.
    bool IsTransient(PEntityHandle Entity) const;

    // What SetTransient() set for this entity.
    bool IsMarkedTransient(PEntityHandle Entity) const;

    // Relative to the parent.
    const PTransform& GetTransform(PEntityHandle Entity) const;
    void SetTransform(PEntityHandle Entity, const PTransform& Transform);

    // Local space to world space. Always matches the current transforms.
    PMatrix GetWorldMatrix(PEntityHandle Entity) const;

    // An entity has at most one component of a type.
    template <typename T>
    T& AddComponent(PEntityHandle Entity, const T& Value = T())
    {
        PE_ASSERT(IsAlive(Entity));
        const int32 TypeIndex = PComponentRegistry::GetTypeIndex<T>();
        return static_cast<PComponentStorage<T>&>(FindOrAddStorage(TypeIndex)).Add(Entity, Value);
    }

    template <typename T>
    void RemoveComponent(PEntityHandle Entity)
    {
        PE_ASSERT(IsAlive(Entity));
        PComponentStorage<T>* Storage = FindStorage<T>();
        PE_VERIFY(Storage && Storage->Remove(Entity));
    }

    // nullptr if the entity has no component of the type.
    template <typename T>
    T* FindComponent(PEntityHandle Entity)
    {
        PE_ASSERT(IsAlive(Entity));
        PComponentStorage<T>* Storage = FindStorage<T>();
        return Storage ? Storage->Find(Entity) : nullptr;
    }

    template <typename T>
    const T* FindComponent(PEntityHandle Entity) const
    {
        PE_ASSERT(IsAlive(Entity));
        PComponentStorage<T>* Storage = FindStorage<T>();
        return Storage ? Storage->Find(Entity) : nullptr;
    }

    // For code that does not know the types, such as scene files. TypeIndex is an index of PComponentRegistry.
    void* FindComponent(PEntityHandle Entity, int32 TypeIndex);
    const void* FindComponent(PEntityHandle Entity, int32 TypeIndex) const;

    // Default-constructed.
    void* AddComponent(PEntityHandle Entity, int32 TypeIndex);

    // The entity must have a component of the type.
    void RemoveComponent(PEntityHandle Entity, int32 TypeIndex);

    template <typename T>
    int32 GetComponentCount() const
    {
        const PComponentStorage<T>* Storage = FindStorage<T>();
        return Storage ? Storage->Num() : 0;
    }

    // Calls Function(PEntityHandle, T&) for each component of the type, in the order of the array.
    // Function must not add or remove components of the type, or create or destroy entities.
    template <typename T, typename FunctionType>
    void ForEachComponent(FunctionType Function)
    {
        if (PComponentStorage<T>* Storage = FindStorage<T>())
        {
            Storage->ForEach(Function);
        }
    }

    // Function gets a const T&.
    template <typename T, typename FunctionType>
    void ForEachComponent(FunctionType Function) const
    {
        if (const PComponentStorage<T>* Storage = FindStorage<T>())
        {
            Storage->ForEach(Function);
        }
    }

private:
    // Returns nullptr if no component of the type was added yet.
    template <typename T>
    PComponentStorage<T>* FindStorage() const
    {
        const int32 TypeIndex = PComponentRegistry::GetTypeIndex<T>();
        return TypeIndex < Storages.Num() ? static_cast<PComponentStorage<T>*>(Storages[TypeIndex].Get()) : nullptr;
    }

    PComponentStorageBase& FindOrAddStorage(int32 TypeIndex);

    // The children of the parent, or the root entities if Parent is invalid.
    PArray<PEntityHandle>& GetSiblings(PEntityHandle Parent);

    // Does not remove the entity from its siblings.
    void DestroySubtree(PEntityHandle Entity);

    // Marks the world matrices of the entity and its descendants to be computed again.
    void InvalidateWorldMatrix(PEntityHandle Entity);

    PHandlePool<PEntity> Entities;
    PArray<PEntityHandle> RootEntities;

    // Indexed by the type index of PComponentRegistry. Null until the first component of the type.
    PArray<PUniquePtr<PComponentStorageBase>> Storages;
};
