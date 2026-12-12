#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Hash.h"

#include <type_traits>
#include <unordered_map>
#include <utility>

template <typename KeyType, typename ValueType>
struct PMapItem
{
    const KeyType& Key;
    ValueType& Value;
};

template <typename KeyType, typename ValueType, typename StorageIteratorType>
class PMapIterator
{
public:
    explicit PMapIterator(StorageIteratorType InStorage) : Storage(InStorage)
    {
    }

    PMapItem<KeyType, ValueType> operator*() const
    {
        return {Storage->first, Storage->second};
    }

    PMapIterator& operator++()
    {
        ++Storage;
        return *this;
    }

    friend bool operator==(const PMapIterator&, const PMapIterator&) = default;

private:
    StorageIteratorType Storage;
};

// An unordered hash map. A key is an integer, an enum, a PString or a type with "uint64 GetHash() const".
// Iterate with "for (const auto& [Key, Value] : Map)".
template <typename KeyType, typename ValueType>
class PMap
{
private:
    struct PKeyHash
    {
        size_t operator()(const KeyType& Key) const
        {
            if constexpr (std::is_integral_v<KeyType> || std::is_enum_v<KeyType>)
            {
                return PHash::Combine(0, static_cast<uint64>(Key));
            }
            else if constexpr (std::is_same_v<KeyType, PString>)
            {
                return PHash::HashBytes(Key.CStr(), static_cast<uint64>(Key.Length()));
            }
            else
            {
                return Key.GetHash();
            }
        }
    };

    using PStorage = std::unordered_map<KeyType, ValueType, PKeyHash>;

public:
    using PIterator = PMapIterator<KeyType, ValueType, typename PStorage::iterator>;
    using PConstIterator = PMapIterator<KeyType, const ValueType, typename PStorage::const_iterator>;

    int32 Num() const
    {
        return static_cast<int32>(Storage.size());
    }

    bool IsEmpty() const
    {
        return Storage.empty();
    }

    void Clear()
    {
        Storage.clear();
    }

    // Returns nullptr if the key does not exist. The pointer is valid until the map changes.
    ValueType* Find(const KeyType& Key)
    {
        const auto Found = Storage.find(Key);
        return Found != Storage.end() ? &Found->second : nullptr;
    }

    const ValueType* Find(const KeyType& Key) const
    {
        const auto Found = Storage.find(Key);
        return Found != Storage.end() ? &Found->second : nullptr;
    }

    bool Contains(const KeyType& Key) const
    {
        return Find(Key) != nullptr;
    }

    // Replaces the value if the key exists.
    ValueType& Add(const KeyType& Key, ValueType Value)
    {
        return Storage.insert_or_assign(Key, std::move(Value)).first->second;
    }

    // Adds a default-constructed value if the key does not exist.
    ValueType& FindOrAdd(const KeyType& Key)
    {
        return Storage.try_emplace(Key).first->second;
    }

    // Returns false if the key does not exist.
    bool Remove(const KeyType& Key)
    {
        return Storage.erase(Key) > 0;
    }

    PIterator Begin()
    {
        return PIterator(Storage.begin());
    }

    PConstIterator Begin() const
    {
        return PConstIterator(Storage.begin());
    }

    PIterator End()
    {
        return PIterator(Storage.end());
    }

    PConstIterator End() const
    {
        return PConstIterator(Storage.end());
    }

    friend PIterator begin(PMap& Map)
    {
        return Map.Begin();
    }

    friend PConstIterator begin(const PMap& Map)
    {
        return Map.Begin();
    }

    friend PIterator end(PMap& Map)
    {
        return Map.End();
    }

    friend PConstIterator end(const PMap& Map)
    {
        return Map.End();
    }

private:
    PStorage Storage;
};
