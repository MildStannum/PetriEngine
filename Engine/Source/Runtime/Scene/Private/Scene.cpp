#include "Scene/Scene.h"

#include <utility>

struct PEntity
{
    PString Name;
    PEntityHandle Parent;
    PArray<PEntityHandle> Children;
    PTransform Transform;
    bool bTransient = false;

    // Valid if bWorldMatrixDirty is false. When an entity is dirty, all its descendants are too.
    mutable PMatrix WorldMatrix;
    mutable bool bWorldMatrixDirty = true;
};

PScene::PScene() = default;

PScene::~PScene() = default;

void PScene::CopyFrom(const PScene& Other)
{
    Entities.CopyFrom(Other.Entities);
    RootEntities = Other.RootEntities;
    Storages.Clear();
    for (const PUniquePtr<PComponentStorageBase>& Storage : Other.Storages)
    {
        Storages.Add(Storage ? Storage->Clone() : PUniquePtr<PComponentStorageBase>());
    }
}

PEntityHandle PScene::CreateEntity(PStringView Name, PEntityHandle Parent)
{
    PEntity NewEntity;
    NewEntity.Name = PString(Name);
    NewEntity.Parent = Parent;
    const PEntityHandle Entity = Entities.Add(std::move(NewEntity));
    GetSiblings(Parent).Add(Entity);
    return Entity;
}

void PScene::DestroyEntity(PEntityHandle Entity)
{
    PArray<PEntityHandle>& Siblings = GetSiblings(GetParent(Entity));
    Siblings.RemoveAt(Siblings.IndexOf(Entity));
    DestroySubtree(Entity);
}

bool PScene::IsAlive(PEntityHandle Entity) const
{
    return Entities.Contains(Entity);
}

int32 PScene::GetEntityCount() const
{
    return Entities.Num();
}

const PString& PScene::GetName(PEntityHandle Entity) const
{
    return Entities.Get(Entity).Name;
}

void PScene::SetName(PEntityHandle Entity, PStringView Name)
{
    Entities.Get(Entity).Name = PString(Name);
}

PEntityHandle PScene::GetParent(PEntityHandle Entity) const
{
    return Entities.Get(Entity).Parent;
}

const PArray<PEntityHandle>& PScene::GetChildren(PEntityHandle Entity) const
{
    return Entities.Get(Entity).Children;
}

const PArray<PEntityHandle>& PScene::GetRootEntities() const
{
    return RootEntities;
}

void PScene::SetParent(PEntityHandle Entity, PEntityHandle NewParent, int32 Index)
{
    PE_ASSERT(IsAlive(Entity));
    PE_ASSERT(!NewParent.IsValid() || (NewParent != Entity && !IsDescendantOf(NewParent, Entity)));
    PArray<PEntityHandle>& Siblings = GetSiblings(GetParent(Entity));
    Siblings.RemoveAt(Siblings.IndexOf(Entity));
    Entities.Get(Entity).Parent = NewParent;
    PArray<PEntityHandle>& NewSiblings = GetSiblings(NewParent);
    NewSiblings.Insert(Index == IndexNone ? NewSiblings.Num() : Index, Entity);
    InvalidateWorldMatrix(Entity);
}

bool PScene::IsDescendantOf(PEntityHandle Entity, PEntityHandle Ancestor) const
{
    PE_ASSERT(IsAlive(Ancestor));
    for (PEntityHandle Parent = GetParent(Entity); Parent.IsValid(); Parent = GetParent(Parent))
    {
        if (Parent == Ancestor)
        {
            return true;
        }
    }
    return false;
}

void PScene::SetTransient(PEntityHandle Entity, bool bTransient)
{
    Entities.Get(Entity).bTransient = bTransient;
}

bool PScene::IsTransient(PEntityHandle Entity) const
{
    const PEntity& Target = Entities.Get(Entity);
    return Target.bTransient || (Target.Parent.IsValid() && IsTransient(Target.Parent));
}

bool PScene::IsMarkedTransient(PEntityHandle Entity) const
{
    return Entities.Get(Entity).bTransient;
}

const PTransform& PScene::GetTransform(PEntityHandle Entity) const
{
    return Entities.Get(Entity).Transform;
}

void PScene::SetTransform(PEntityHandle Entity, const PTransform& Transform)
{
    Entities.Get(Entity).Transform = Transform;
    InvalidateWorldMatrix(Entity);
}

PMatrix PScene::GetWorldMatrix(PEntityHandle Entity) const
{
    const PEntity& Target = Entities.Get(Entity);
    if (Target.bWorldMatrixDirty)
    {
        Target.WorldMatrix = Target.Transform.ToMatrix();
        if (Target.Parent.IsValid())
        {
            Target.WorldMatrix = Target.WorldMatrix * GetWorldMatrix(Target.Parent);
        }
        Target.bWorldMatrixDirty = false;
    }
    return Target.WorldMatrix;
}

void* PScene::FindComponent(PEntityHandle Entity, int32 TypeIndex)
{
    PE_ASSERT(IsAlive(Entity));
    PComponentStorageBase* Storage = TypeIndex < Storages.Num() ? Storages[TypeIndex].Get() : nullptr;
    return Storage ? Storage->FindUntyped(Entity) : nullptr;
}

const void* PScene::FindComponent(PEntityHandle Entity, int32 TypeIndex) const
{
    PE_ASSERT(IsAlive(Entity));
    PComponentStorageBase* Storage = TypeIndex < Storages.Num() ? Storages[TypeIndex].Get() : nullptr;
    return Storage ? Storage->FindUntyped(Entity) : nullptr;
}

void* PScene::AddComponent(PEntityHandle Entity, int32 TypeIndex)
{
    PE_ASSERT(IsAlive(Entity));
    return FindOrAddStorage(TypeIndex).AddDefault(Entity);
}

void PScene::RemoveComponent(PEntityHandle Entity, int32 TypeIndex)
{
    PE_ASSERT(IsAlive(Entity));
    PComponentStorageBase* Storage = TypeIndex < Storages.Num() ? Storages[TypeIndex].Get() : nullptr;
    PE_VERIFY(Storage && Storage->Remove(Entity));
}

PComponentStorageBase& PScene::FindOrAddStorage(int32 TypeIndex)
{
    if (Storages.Num() <= TypeIndex)
    {
        Storages.SetNum(TypeIndex + 1);
    }
    PUniquePtr<PComponentStorageBase>& Storage = Storages[TypeIndex];
    if (!Storage)
    {
        Storage = PComponentRegistry::MakeStorage(TypeIndex);
    }
    return *Storage;
}

PArray<PEntityHandle>& PScene::GetSiblings(PEntityHandle Parent)
{
    return Parent.IsValid() ? Entities.Get(Parent).Children : RootEntities;
}

void PScene::DestroySubtree(PEntityHandle Entity)
{
    const PArray<PEntityHandle> Children = std::move(Entities.Get(Entity).Children);
    for (const PEntityHandle Child : Children)
    {
        DestroySubtree(Child);
    }
    for (const PUniquePtr<PComponentStorageBase>& Storage : Storages)
    {
        if (Storage)
        {
            Storage->Remove(Entity);
        }
    }
    Entities.Remove(Entity);
}

void PScene::InvalidateWorldMatrix(PEntityHandle Entity)
{
    const PEntity& Target = Entities.Get(Entity);
    if (Target.bWorldMatrixDirty)
    {
        return;
    }
    Target.bWorldMatrixDirty = true;
    for (const PEntityHandle Child : Target.Children)
    {
        InvalidateWorldMatrix(Child);
    }
}
