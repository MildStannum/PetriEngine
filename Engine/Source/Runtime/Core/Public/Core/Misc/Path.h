#pragma once

#include "Core/Containers/String.h"

#include <filesystem>
#include <format>

// A file path with '/' separators and no trailing separator, except for a root such as "C:/".
class PPath
{
public:
    PPath() = default;
    PPath(const char* Text);
    explicit PPath(PStringView Text);

    // Converts to UTF-8 on every call.
    PString ToString() const;
    bool IsEmpty() const;
    bool IsAbsolute() const;

    // An Other that starts with a root, such as "C:/" or "/", replaces the left side.
    PPath operator/(const PPath& Other) const;

    // Empty when there is no parent.
    PPath GetParent() const;
    PString GetFileName() const;

    // The file name up to the last dot.
    PString GetStem() const;

    // Includes the dot. Empty when there is none.
    PString GetExtension() const;

    // Resolves "." and ".." without looking at the disk.
    PPath GetNormalized() const;

    // Case-sensitive.
    friend bool operator==(const PPath& Left, const PPath& Right);

private:
    friend class PFileSystem;

    static PPath FromNative(const std::filesystem::path& Native);

    std::filesystem::path Storage;
};

template <>
struct std::formatter<PPath> : std::formatter<PStringView>
{
    auto format(const PPath& Path, std::format_context& Context) const
    {
        return std::formatter<PStringView>::format(Path.ToString(), Context);
    }
};
