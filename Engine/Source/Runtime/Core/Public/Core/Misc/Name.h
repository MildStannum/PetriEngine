#pragma once

#include "Core/Containers/String.h"
#include "Core/Containers/StringView.h"
#include "Core/CoreTypes.h"

#include <format>

// A registered text that is compared as an integer. Case-sensitive. An empty text is the empty name.
class PName
{
public:
    // The empty name.
    PName() = default;

    // Registers the text if it is new. Thread-safe.
    PName(const char* Text);
    explicit PName(PStringView Text);

    bool IsNone() const;

    // The reference stays valid until the program ends.
    const PString& ToString() const;
    uint64 GetHash() const;

    friend bool operator==(PName, PName) = default;

private:
    uint32 Id = 0;
};

template <>
struct std::formatter<PName> : std::formatter<PStringView>
{
    auto format(PName Name, std::format_context& Context) const
    {
        return std::formatter<PStringView>::format(Name.ToString(), Context);
    }
};
