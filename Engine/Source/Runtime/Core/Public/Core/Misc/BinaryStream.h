#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"

#include <cstring>
#include <type_traits>

// Appends values to a byte array, in the layout of this machine. For caches.
class PBinaryWriter
{
public:
    void Write(const void* Data, int32 Size)
    {
        if (Size > 0)
        {
            const int32 Offset = Bytes.Num();
            Bytes.SetNum(Offset + Size);
            std::memcpy(Bytes.GetData() + Offset, Data, static_cast<size_t>(Size));
        }
    }

    template <typename T>
    void WriteValue(T Value)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        Write(&Value, sizeof(Value));
    }

    void WriteText(PStringView Text)
    {
        WriteValue(static_cast<uint32>(Text.Length()));
        Write(Text.GetData(), Text.Length());
    }

    template <typename T>
    void WriteArray(const PArray<T>& Items)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        WriteValue(static_cast<uint32>(Items.Num()));
        Write(Items.GetData(), Items.Num() * static_cast<int32>(sizeof(T)));
    }

    PArray<uint8> Bytes;
};

// Reads what PBinaryWriter wrote. Every function returns false at the end of the data.
class PBinaryReader
{
public:
    PBinaryReader(const uint8* InData, int32 InSize) : Data(InData), Size(InSize)
    {
    }

    template <typename T>
    bool ReadValue(T& OutValue)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        if (Size < static_cast<int32>(sizeof(T)))
        {
            return false;
        }
        std::memcpy(&OutValue, Data, sizeof(T));
        Skip(sizeof(T));
        return true;
    }

    bool ReadText(PString& OutText)
    {
        uint32 Length = 0;
        if (!ReadValue(Length) || Length > static_cast<uint32>(Size))
        {
            return false;
        }
        OutText = PString(PStringView(reinterpret_cast<const char*>(Data), static_cast<int32>(Length)));
        Skip(static_cast<int32>(Length));
        return true;
    }

    template <typename T>
    bool ReadArray(PArray<T>& OutItems)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        uint32 Count = 0;
        if (!ReadValue(Count) || Count * static_cast<uint64>(sizeof(T)) > static_cast<uint64>(Size))
        {
            return false;
        }
        OutItems.SetNum(static_cast<int32>(Count));
        if (Count > 0)
        {
            std::memcpy(OutItems.GetData(), Data, Count * sizeof(T));
            Skip(static_cast<int32>(Count * sizeof(T)));
        }
        return true;
    }

private:
    void Skip(int32 Count)
    {
        Data += Count;
        Size -= Count;
    }

    const uint8* Data;
    int32 Size;
};
