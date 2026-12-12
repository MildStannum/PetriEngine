#pragma once

#include "Core/Containers/String.h"

#include <string>

// Owns UTF-16 text. Use it only at Win32, D3D, and DXC boundaries. Lengths are in UTF-16 code units.
class PWideString
{
public:
    PWideString() = default;
    explicit PWideString(PStringView Utf8);

    const wchar_t* CStr() const;
    int32 Length() const;
    bool IsEmpty() const;

    static PString ToUtf8(const wchar_t* Wide);
    static PString ToUtf8(const wchar_t* Wide, int32 Length);

private:
    std::wstring Storage;
};
