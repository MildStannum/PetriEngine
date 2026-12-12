#include "Core/Containers/WideString.h"

#include "Core/Containers/Array.h"

#include <Windows.h>

#include <cwchar>

PWideString::PWideString(PStringView Utf8)
{
    // The conversion API rejects empty input.
    if (Utf8.IsEmpty())
    {
        return;
    }

    const int32 WideLength = MultiByteToWideChar(CP_UTF8, 0, Utf8.GetData(), Utf8.Length(), nullptr, 0);
    Storage.resize(WideLength);
    MultiByteToWideChar(CP_UTF8, 0, Utf8.GetData(), Utf8.Length(), Storage.data(), WideLength);
}

const wchar_t* PWideString::CStr() const
{
    return Storage.c_str();
}

int32 PWideString::Length() const
{
    return static_cast<int32>(Storage.size());
}

bool PWideString::IsEmpty() const
{
    return Storage.empty();
}

PString PWideString::ToUtf8(const wchar_t* Wide)
{
    return Wide ? ToUtf8(Wide, static_cast<int32>(std::wcslen(Wide))) : PString();
}

PString PWideString::ToUtf8(const wchar_t* Wide, int32 Length)
{
    if (Length == 0)
    {
        return PString();
    }

    PArray<char> Utf8;
    Utf8.SetNum(WideCharToMultiByte(CP_UTF8, 0, Wide, Length, nullptr, 0, nullptr, nullptr));
    WideCharToMultiByte(CP_UTF8, 0, Wide, Length, Utf8.GetData(), Utf8.Num(), nullptr, nullptr);
    return PString(PStringView(Utf8.GetData(), Utf8.Num()));
}
