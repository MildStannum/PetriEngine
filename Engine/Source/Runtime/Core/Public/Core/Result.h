#pragma once

#include "Core/Assert.h"
#include "Core/Containers/String.h"

#include <utility>
#include <variant>

struct PError
{
    PString Message;
};

// The value of an operation, or why it failed. Use it only for failures the caller can recover from.
template <typename T>
class PResult
{
public:
    PResult(T Value) : Storage(std::in_place_index<0>, std::move(Value))
    {
    }

    PResult(PError Error) : Storage(std::in_place_index<1>, std::move(Error))
    {
    }

    bool IsOk() const
    {
        return Storage.index() == 0;
    }

    T& GetValue()
    {
        PE_ASSERT(IsOk());
        return *std::get_if<0>(&Storage);
    }

    const T& GetValue() const
    {
        PE_ASSERT(IsOk());
        return *std::get_if<0>(&Storage);
    }

    const PString& GetError() const
    {
        PE_ASSERT(!IsOk());
        return std::get_if<1>(&Storage)->Message;
    }

private:
    std::variant<T, PError> Storage;
};

// Succeeds when default-constructed.
template <>
class PResult<void>
{
public:
    PResult() = default;

    PResult(PError InError) : Error(std::move(InError)), bOk(false)
    {
    }

    bool IsOk() const
    {
        return bOk;
    }

    const PString& GetError() const
    {
        PE_ASSERT(!IsOk());
        return Error.Message;
    }

private:
    PError Error;
    bool bOk = true;
};
