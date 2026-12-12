#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Result.h"

// A 128-bit identifier that is unique without a central list.
struct PGuid
{
    uint64 High = 0;
    uint64 Low = 0;

    // A new random value.
    static PGuid Generate();

    // False for the default value, all zero.
    bool IsValid() const;

    // Lowercase, such as "3f2a9c1e-7b4d-4e0a-9c55-0d1e2f3a4b5c".
    PString ToString() const;

    // Accepts both cases. Fails for any other form.
    static PResult<PGuid> Parse(PStringView Text);
    uint64 GetHash() const;

    friend bool operator==(const PGuid&, const PGuid&) = default;
};
