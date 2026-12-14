#pragma once

#include "Core/Assert.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Math.h"

#include <optional>
#include <utility>

// Not thread-safe. Add() may move the items, so do not keep pointers to them.
template <typename T>
class PHandlePool
{
public:
    PHandle<T> Add(T&& Item)
    {
        uint32 Index = 0;
        if (FreeIndices.IsEmpty())
        {
            Index = static_cast<uint32>(Slots.Num());
            Slots.Emplace();
        }
        else
        {
            Index = FreeIndices.Pop();
        }

        PSlot& Slot = Slots[Index];
        Slot.Item.emplace(std::move(Item));
        Slot.Generation = NextGeneration++;
        return {Index, Slot.Generation};
    }

    void Remove(PHandle<T> Handle)
    {
        PE_ASSERT(Contains(Handle));
        Slots[Handle.Index].Item.reset();
        FreeIndices.Add(Handle.Index);
    }

    // The items of Other keep their handles. Those of other items that were here stay dead, also after more is added.
    void CopyFrom(const PHandlePool& Other)
    {
        Slots = Other.Slots;
        FreeIndices = Other.FreeIndices;
        NextGeneration = PMath::Max(NextGeneration, Other.NextGeneration);
    }

    // Returns nullptr if the item no longer exists.
    T* Find(PHandle<T> Handle)
    {
        return Contains(Handle) ? &*Slots[Handle.Index].Item : nullptr;
    }

    const T* Find(PHandle<T> Handle) const
    {
        return Contains(Handle) ? &*Slots[Handle.Index].Item : nullptr;
    }

    T& Get(PHandle<T> Handle)
    {
        T* Item = Find(Handle);
        PE_ASSERT(Item);
        return *Item;
    }

    const T& Get(PHandle<T> Handle) const
    {
        const T* Item = Find(Handle);
        PE_ASSERT(Item);
        return *Item;
    }

    bool Contains(PHandle<T> Handle) const
    {
        if (Handle.Index >= static_cast<uint32>(Slots.Num()))
        {
            return false;
        }
        const PSlot& Slot = Slots[Handle.Index];
        return Slot.Item.has_value() && Slot.Generation == Handle.Generation;
    }

    int32 Num() const
    {
        return Slots.Num() - FreeIndices.Num();
    }

    template <typename FunctionType>
    void ForEach(FunctionType Function)
    {
        for (PSlot& Slot : Slots)
        {
            if (Slot.Item)
            {
                Function(*Slot.Item);
            }
        }
    }

private:
    struct PSlot
    {
        std::optional<T> Item;
        uint32 Generation = 0;
    };

    PArray<PSlot> Slots;
    PArray<uint32> FreeIndices;

    // Of the whole pool, so that no two items ever have the same handle.
    uint32 NextGeneration = 0;
};
