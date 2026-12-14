#pragma once

#include "Core/Assert.h"
#include "Core/CoreTypes.h"

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

// Leaves new items of trivial types without a value when std::vector gives none.
template <typename T>
class PArrayAllocator : public std::allocator<T>
{
public:
    PArrayAllocator() = default;

    template <typename OtherType>
    PArrayAllocator(const PArrayAllocator<OtherType>& Other) : std::allocator<T>(Other)
    {
    }

    template <typename ItemType>
    void construct(ItemType* Item) // NOLINT(readability-identifier-naming)
    {
        if constexpr (!std::is_trivially_default_constructible_v<ItemType>)
        {
            std::construct_at(Item);
        }
    }
};

template <typename T>
class PArray
{
    static_assert(!std::is_same_v<T, bool>, "std::vector<bool> has no contiguous storage. Use PArray<uint8>.");

public:
    PArray() = default;

    PArray(std::initializer_list<T> Items) : Storage(Items)
    {
    }

    int32 Num() const
    {
        return static_cast<int32>(Storage.size());
    }

    bool IsEmpty() const
    {
        return Storage.empty();
    }

    T& operator[](int32 Index)
    {
        PE_ASSERT(IsValidIndex(Index));
        return Storage[Index];
    }

    const T& operator[](int32 Index) const
    {
        PE_ASSERT(IsValidIndex(Index));
        return Storage[Index];
    }

    T& Last()
    {
        PE_ASSERT(!IsEmpty());
        return Storage.back();
    }

    const T& Last() const
    {
        PE_ASSERT(!IsEmpty());
        return Storage.back();
    }

    T* GetData()
    {
        return Storage.data();
    }

    const T* GetData() const
    {
        return Storage.data();
    }

    int32 Add(const T& Item)
    {
        Storage.push_back(Item);
        return Num() - 1;
    }

    int32 Add(T&& Item)
    {
        Storage.push_back(std::move(Item));
        return Num() - 1;
    }

    template <typename... ArgTypes>
    T& Emplace(ArgTypes&&... Args)
    {
        if constexpr (sizeof...(ArgTypes) == 0)
        {
            return Storage.emplace_back(T());
        }
        else
        {
            return Storage.emplace_back(std::forward<ArgTypes>(Args)...);
        }
    }

    void Append(const PArray& Other)
    {
        // Inserting a vector's own range into itself is undefined.
        PE_ASSERT(this != &Other);
        Storage.insert(Storage.end(), Other.Storage.begin(), Other.Storage.end());
    }

    void Insert(int32 Index, const T& Item)
    {
        PE_ASSERT(Index >= 0 && Index <= Num());
        Storage.insert(Storage.begin() + Index, Item);
    }

    // Keeps the order of the remaining items.
    void RemoveAt(int32 Index)
    {
        PE_ASSERT(IsValidIndex(Index));
        Storage.erase(Storage.begin() + Index);
    }

    // Moves the last item into the gap, so the order changes.
    void RemoveAtSwap(int32 Index)
    {
        PE_ASSERT(IsValidIndex(Index));
        if (Index != Num() - 1)
        {
            Storage[Index] = std::move(Storage.back());
        }
        Storage.pop_back();
    }

    T Pop()
    {
        PE_ASSERT(!IsEmpty());
        T Item = std::move(Storage.back());
        Storage.pop_back();
        return Item;
    }

    void Reserve(int32 Count)
    {
        Storage.reserve(Count);
    }

    void SetNum(int32 Count)
    {
        PE_ASSERT(Count >= 0);
        if constexpr (std::is_trivially_default_constructible_v<T>)
        {
            Storage.resize(Count, T());
        }
        else
        {
            Storage.resize(Count);
        }
    }

    // For items that are written before they are read. New items have no value.
    void SetNumUninitialized(int32 Count)
    {
        static_assert(std::is_trivially_default_constructible_v<T>);
        PE_ASSERT(Count >= 0);
#if PE_BUILD_DEBUG
        // Without the optimizer, construct() is called for each item, which is slower than to write zeros.
        Storage.resize(Count, T());
#else
        Storage.resize(Count);
#endif
    }

    // Keeps the capacity.
    void Clear()
    {
        Storage.clear();
    }

    int32 IndexOf(const T& Item) const
    {
        const auto Found = std::find(Storage.begin(), Storage.end(), Item);
        return Found != Storage.end() ? static_cast<int32>(Found - Storage.begin()) : IndexNone;
    }

    bool Contains(const T& Item) const
    {
        return IndexOf(Item) != IndexNone;
    }

    void Sort()
    {
        std::sort(Storage.begin(), Storage.end());
    }

    // Predicate(A, B) returns true when A comes before B.
    template <typename PredicateType>
    void Sort(PredicateType Predicate)
    {
        std::sort(Storage.begin(), Storage.end(), Predicate);
    }

    T* Begin()
    {
        return GetData();
    }

    const T* Begin() const
    {
        return GetData();
    }

    T* End()
    {
        return GetData() + Num();
    }

    const T* End() const
    {
        return GetData() + Num();
    }

    friend bool operator==(const PArray& Left, const PArray& Right)
    {
        return Left.Storage == Right.Storage;
    }

    friend T* begin(PArray& Array)
    {
        return Array.Begin();
    }

    friend const T* begin(const PArray& Array)
    {
        return Array.Begin();
    }

    friend T* end(PArray& Array)
    {
        return Array.End();
    }

    friend const T* end(const PArray& Array)
    {
        return Array.End();
    }

private:
    bool IsValidIndex(int32 Index) const
    {
        return Index >= 0 && Index < Num();
    }

    std::vector<T, PArrayAllocator<T>> Storage;
};
