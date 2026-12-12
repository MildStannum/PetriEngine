#include "Core/Containers/String.h"

PString::PString(const char* Text) : PString(PStringView(Text))
{
}

PString::PString(PStringView Text) : Storage(Text.GetData(), Text.Length())
{
}

PString::operator PStringView() const
{
    return PStringView(CStr(), Length());
}

const char* PString::CStr() const
{
    return Storage.c_str();
}

int32 PString::Length() const
{
    return static_cast<int32>(Storage.size());
}

bool PString::IsEmpty() const
{
    return Storage.empty();
}

void PString::Clear()
{
    Storage.clear();
}

void PString::Reserve(int32 Length)
{
    Storage.reserve(Length);
}

void PString::Append(PStringView Text)
{
    Storage.append(Text.GetData(), Text.Length());
}

PString& PString::operator+=(PStringView Text)
{
    Append(Text);
    return *this;
}

PString operator+(const PString& Left, PStringView Right)
{
    PString Result;
    Result.Reserve(Left.Length() + Right.Length());
    Result.Append(Left);
    Result.Append(Right);
    return Result;
}

const char* PString::Begin() const
{
    return CStr();
}

const char* PString::End() const
{
    return CStr() + Length();
}
