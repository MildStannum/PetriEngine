#pragma once

#include "Core/Assert.h"
#include "Core/Containers/Array.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Scene/Entity.h"

// The components of one type in one scene. Only PScene and PComponentRegistry use these classes.
class PComponentStorageBase
{
public:
    virtual ~PComponentStorageBase() = default;

    // Returns false if the entity has no component of the type.
    virtual bool Remove(PEntityHandle Entity) = 0;
    virtual int32 Num() const = 0;

    // Returns nullptr if the entity has no component of the type.
    virtual void* FindUntyped(PEntityHandle Entity) = 0;
    virtual void* AddDefault(PEntityHandle Entity) = 0;
    virtual PUniquePtr<PComponentStorageBase> Clone() const = 0;
};

template <typename T>
class PComponentStorage : public PComponentStorageBase
{
public:
    T& Add(PEntityHandle Entity, const T& Value)
    {
        PE_ASSERT(FindIndex(Entity) == IndexNone);
        const int32 EntityIndex = static_cast<int32>(Entity.Index);
        while (ValueIndices.Num() <= EntityIndex)
        {
            ValueIndices.Add(IndexNone);
        }
        ValueIndices[EntityIndex] = Values.Add(Value);
        Owners.Add(Entity);
        return Values.Last();
    }

    bool Remove(PEntityHandle Entity) override
    {
        const int32 Index = FindIndex(Entity);
        if (Index == IndexNone)
        {
            return false;
        }

        // The last value moves to the index. The order matters when the removed value is the last one.
        ValueIndices[static_cast<int32>(Owners.Last().Index)] = Index;
        ValueIndices[static_cast<int32>(Entity.Index)] = IndexNone;
        Values.RemoveAtSwap(Index);
        Owners.RemoveAtSwap(Index);
        return true;
    }

    int32 Num() const override
    {
        return Values.Num();
    }

    void* FindUntyped(PEntityHandle Entity) override
    {
        return Find(Entity);
    }

    void* AddDefault(PEntityHandle Entity) override
    {
        return &Add(Entity, T());
    }

    PUniquePtr<PComponentStorageBase> Clone() const override
    {
        return PUniquePtr<PComponentStorage>::Make(*this);
    }

    T* Find(PEntityHandle Entity)
    {
        const int32 Index = FindIndex(Entity);
        return Index != IndexNone ? &Values[Index] : nullptr;
    }

    template <typename FunctionType>
    void ForEach(FunctionType& Function)
    {
        for (int32 Index = 0; Index < Values.Num(); ++Index)
        {
            Function(Owners[Index], Values[Index]);
        }
    }

    template <typename FunctionType>
    void ForEach(FunctionType& Function) const
    {
        for (int32 Index = 0; Index < Values.Num(); ++Index)
        {
            Function(Owners[Index], Values[Index]);
        }
    }

private:
    int32 FindIndex(PEntityHandle Entity) const
    {
        const int32 EntityIndex = static_cast<int32>(Entity.Index);
        return EntityIndex < ValueIndices.Num() ? ValueIndices[EntityIndex] : IndexNone;
    }

    PArray<T> Values;

    // The entity of each value.
    PArray<PEntityHandle> Owners;

    // The index of the value for each PEntityHandle::Index, or IndexNone.
    PArray<int32> ValueIndices;
};
