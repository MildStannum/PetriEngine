#include "Core/Misc/Guid.h"

#include "Core/Misc/Hash.h"

namespace
{
constexpr int32 TextLength = 36;

bool IsDashIndex(int32 Index)
{
    return Index == 8 || Index == 13 || Index == 18 || Index == 23;
}

// IndexNone if the character is not a hexadecimal digit.
int32 ToDigit(char Character)
{
    if (Character >= '0' && Character <= '9')
    {
        return Character - '0';
    }
    if (Character >= 'a' && Character <= 'f')
    {
        return Character - 'a' + 10;
    }
    if (Character >= 'A' && Character <= 'F')
    {
        return Character - 'A' + 10;
    }
    return IndexNone;
}
}

bool PGuid::IsValid() const
{
    return High != 0 || Low != 0;
}

PString PGuid::ToString() const
{
    return PString::Format(
        "{:08x}-{:04x}-{:04x}-{:04x}-{:012x}",
        High >> 32,
        (High >> 16) & 0xFFFF,
        High & 0xFFFF,
        Low >> 48,
        Low & 0xFFFFFFFFFFFF);
}

PResult<PGuid> PGuid::Parse(PStringView Text)
{
    const PError Error = {PString::Format("Not a GUID: '{}'", Text)};
    if (Text.Length() != TextLength)
    {
        return Error;
    }

    PGuid Guid;
    for (int32 Index = 0; Index < TextLength; ++Index)
    {
        if (IsDashIndex(Index))
        {
            if (Text[Index] != '-')
            {
                return Error;
            }
            continue;
        }
        const int32 Digit = ToDigit(Text[Index]);
        if (Digit == IndexNone)
        {
            return Error;
        }
        Guid.High = (Guid.High << 4) | (Guid.Low >> 60);
        Guid.Low = (Guid.Low << 4) | static_cast<uint64>(Digit);
    }
    return Guid;
}

uint64 PGuid::GetHash() const
{
    return PHash::Combine(High, Low);
}
