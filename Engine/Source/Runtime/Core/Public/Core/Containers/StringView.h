#pragma once

#include "Core/Assert.h"
#include "Core/CoreTypes.h"

#include <algorithm>
#include <format>
#include <string_view>

// Non-owning UTF-8 text. Use it only for function parameters. It may not be null-terminated.
class PStringView
{
public:
    PStringView() = default;

    PStringView(const char* Text) : View(Text ? Text : "")
    {
    }

    PStringView(const char* Text, int32 Length) : View(Text, Length)
    {
    }

    const char* GetData() const
    {
        return View.data();
    }

    int32 Length() const
    {
        return static_cast<int32>(View.size());
    }

    bool IsEmpty() const
    {
        return View.empty();
    }

    bool StartsWith(PStringView Prefix) const
    {
        return View.starts_with(Prefix.View);
    }

    // Ignores the case of ASCII letters only.
    bool EqualsIgnoreCase(PStringView Other) const
    {
        return std::ranges::equal(View, Other.View, {}, &ToLower, &ToLower);
    }

    bool EndsWith(PStringView Suffix) const
    {
        return View.ends_with(Suffix.View);
    }

    // Without the last characters.
    PStringView LeftChop(int32 Count) const
    {
        PE_ASSERT(Count >= 0 && Count <= Length());
        return PStringView(GetData(), Length() - Count);
    }

    // Everything after the first Count bytes.
    PStringView RightChop(int32 Count) const
    {
        PE_ASSERT(Count >= 0 && Count <= Length());
        return PStringView(GetData() + Count, Length() - Count);
    }

    char operator[](int32 Index) const
    {
        PE_ASSERT(Index >= 0 && Index < Length());
        return View[Index];
    }

    const char* Begin() const
    {
        return GetData();
    }

    const char* End() const
    {
        return GetData() + Length();
    }

    friend const char* begin(const PStringView& Text)
    {
        return Text.Begin();
    }

    friend const char* end(const PStringView& Text)
    {
        return Text.End();
    }

    // A member taking PStringView would make PString == PString ambiguous in C++20.
    friend bool operator==(PStringView Left, PStringView Right);

    // By the values of the bytes.
    friend bool operator<(PStringView Left, PStringView Right);

private:
    static char ToLower(char Character)
    {
        return Character >= 'A' && Character <= 'Z' ? static_cast<char>(Character - 'A' + 'a') : Character;
    }

    std::string_view View;
};

inline bool operator==(PStringView Left, PStringView Right)
{
    return Left.View == Right.View;
}

inline bool operator<(PStringView Left, PStringView Right)
{
    return Left.View < Right.View;
}

template <>
struct std::formatter<PStringView> : std::formatter<std::string_view>
{
    auto format(PStringView Text, std::format_context& Context) const
    {
        return std::formatter<std::string_view>::format(std::string_view(Text.GetData(), Text.Length()), Context);
    }
};
