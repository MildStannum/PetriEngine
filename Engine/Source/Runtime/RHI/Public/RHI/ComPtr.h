#pragma once

#include "Core/Assert.h"

#include <cstddef>
#include <utility>

// T may be incomplete where the pointer is only declared as a member.
template <typename T>
class PComPtr
{
public:
    PComPtr() = default;

    PComPtr(std::nullptr_t)
    {
    }

    PComPtr(const PComPtr& Other) : Pointer(Other.Pointer)
    {
        if (Pointer)
        {
            Pointer->AddRef();
        }
    }

    PComPtr(PComPtr&& Other) noexcept : Pointer(std::exchange(Other.Pointer, nullptr))
    {
    }

    ~PComPtr()
    {
        Reset();
    }

    PComPtr& operator=(const PComPtr& Other)
    {
        PComPtr Copy(Other);
        std::swap(Pointer, Copy.Pointer);
        return *this;
    }

    PComPtr& operator=(PComPtr&& Other) noexcept
    {
        PComPtr Moved(std::move(Other));
        std::swap(Pointer, Moved.Pointer);
        return *this;
    }

    T* Get() const
    {
        return Pointer;
    }

    T* operator->() const
    {
        PE_ASSERT(Pointer);
        return Pointer;
    }

    explicit operator bool() const
    {
        return Pointer != nullptr;
    }

    void Reset()
    {
        if (T* Old = std::exchange(Pointer, nullptr))
        {
            Old->Release();
        }
    }

    // Must be empty, or the old reference would leak.
    T** GetAddressOf()
    {
        PE_ASSERT(!Pointer);
        return &Pointer;
    }

    void** GetVoidAddressOf()
    {
        return reinterpret_cast<void**>(GetAddressOf());
    }

private:
    T* Pointer = nullptr;
};
