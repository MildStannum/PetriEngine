#pragma once

#include "Core/Containers/StringView.h"

#include <format>
#include <string>
#include <utility>

// Owns UTF-8 text. Lengths are in bytes.
class PString
{
public:
    PString() = default;
    PString(const char* Text);
    explicit PString(PStringView Text);

    operator PStringView() const;

    const char* CStr() const;
    int32 Length() const;
    bool IsEmpty() const;

    void Clear();
    void Reserve(int32 Length);
    void Append(PStringView Text);
    PString& operator+=(PStringView Text);
    friend PString operator+(const PString& Left, PStringView Right);

    const char* Begin() const;
    const char* End() const;

    friend const char* begin(const PString& Text)
    {
        return Text.Begin();
    }

    friend const char* end(const PString& Text)
    {
        return Text.End();
    }

    template <typename... ArgTypes>
    static PString Format(std::format_string<ArgTypes...> Text, ArgTypes&&... Args)
    {
        PString Result;
        Result.Storage = std::format(Text, std::forward<ArgTypes>(Args)...);
        return Result;
    }

private:
    std::string Storage;
};

template <>
struct std::formatter<PString> : std::formatter<PStringView>
{
};
