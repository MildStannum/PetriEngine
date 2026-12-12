#include "Core/Misc/Path.h"

#include "Core/Containers/WideString.h"

#include <string>

namespace
{
PString ToUtf8(const std::wstring& Wide)
{
    return PWideString::ToUtf8(Wide.c_str(), static_cast<int32>(Wide.size()));
}
}

PPath::PPath(const char* Text) : PPath(PStringView(Text))
{
}

PPath::PPath(PStringView Text) : PPath(FromNative(PWideString(Text).CStr()))
{
}

PString PPath::ToString() const
{
    return ToUtf8(Storage.native());
}

bool PPath::IsEmpty() const
{
    return Storage.empty();
}

bool PPath::IsAbsolute() const
{
    return Storage.is_absolute();
}

PPath PPath::operator/(const PPath& Other) const
{
    // The standard operator would add a trailing separator.
    if (Other.IsEmpty())
    {
        return *this;
    }
    return FromNative(Storage / Other.Storage);
}

PPath PPath::GetParent() const
{
    // The standard function returns a root as its own parent.
    return Storage.has_relative_path() ? FromNative(Storage.parent_path()) : PPath();
}

PString PPath::GetFileName() const
{
    return ToUtf8(Storage.filename().native());
}

PString PPath::GetStem() const
{
    const std::wstring Name = Storage.filename().native();
    return ToUtf8(Name.substr(0, Name.rfind(L'.')));
}

PString PPath::GetExtension() const
{
    const std::wstring Name = Storage.filename().native();
    const size_t Dot = Name.rfind(L'.');
    return Dot != std::wstring::npos ? ToUtf8(Name.substr(Dot)) : PString();
}

PPath PPath::GetNormalized() const
{
    const std::filesystem::path Normal = Storage.lexically_normal();
    // The standard function writes an empty result as ".".
    return Normal == L"." ? PPath() : FromNative(Normal);
}

bool operator==(const PPath& Left, const PPath& Right)
{
    return Left.Storage.native() == Right.Storage.native();
}

PPath PPath::FromNative(const std::filesystem::path& Native)
{
    std::wstring Text = Native.generic_wstring();
    if (Native.has_relative_path())
    {
        while (Text.ends_with(L'/'))
        {
            Text.pop_back();
        }
    }

    PPath Result;
    Result.Storage = std::move(Text);
    return Result;
}
