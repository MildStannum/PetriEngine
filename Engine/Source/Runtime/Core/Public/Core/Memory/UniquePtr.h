#pragma once

#include "Core/Assert.h"

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

template <typename T>
class PUniquePtr
{
    static_assert(!std::is_array_v<T>, "Use PArray for arrays.");

public:
    PUniquePtr() = default;

    PUniquePtr(std::nullptr_t)
    {
    }

    template <typename DerivedType>
        requires std::is_convertible_v<DerivedType*, T*>
    PUniquePtr(PUniquePtr<DerivedType>&& Other) : Storage(std::move(Other.Storage))
    {
    }

    template <typename... ArgTypes>
    static PUniquePtr Make(ArgTypes&&... Args)
    {
        PUniquePtr Result;
        Result.Storage = std::make_unique<T>(std::forward<ArgTypes>(Args)...);
        return Result;
    }

    T* Get() const
    {
        return Storage.get();
    }

    T* operator->() const
    {
        PE_ASSERT(IsValid());
        return Get();
    }

    T& operator*() const
    {
        PE_ASSERT(IsValid());
        return *Get();
    }

    bool IsValid() const
    {
        return Get() != nullptr;
    }

    explicit operator bool() const
    {
        return IsValid();
    }

    void Reset()
    {
        Storage.reset();
    }

    // Gives up ownership. The caller must delete the object.
    [[nodiscard]] T* Release()
    {
        return Storage.release();
    }

    bool operator==(std::nullptr_t) const
    {
        return !IsValid();
    }

private:
    template <typename OtherType>
    friend class PUniquePtr;

    std::unique_ptr<T> Storage;
};
