#include "Core/Misc/Guid.h"
#include "Core/Platform/HResult.h"

#include <Windows.h>

#include <objbase.h>

PGuid PGuid::Generate()
{
    GUID Native = {};
    PE_CHECK_HR(CoCreateGuid(&Native));

    PGuid Guid;
    Guid.High = (static_cast<uint64>(Native.Data1) << 32) | (static_cast<uint64>(Native.Data2) << 16) | Native.Data3;
    for (const uint8 Byte : Native.Data4)
    {
        Guid.Low = (Guid.Low << 8) | Byte;
    }
    return Guid;
}
