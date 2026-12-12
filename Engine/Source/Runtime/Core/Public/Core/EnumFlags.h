#pragma once

#include <type_traits>

// Defines the bitwise operators for an enum class.
#define PE_ENUM_FLAGS(EnumType)                                                        \
    constexpr EnumType operator|(EnumType A, EnumType B)                               \
    {                                                                                  \
        using PValue = std::underlying_type_t<EnumType>;                               \
        return static_cast<EnumType>(static_cast<PValue>(A) | static_cast<PValue>(B)); \
    }                                                                                  \
    constexpr EnumType operator&(EnumType A, EnumType B)                               \
    {                                                                                  \
        using PValue = std::underlying_type_t<EnumType>;                               \
        return static_cast<EnumType>(static_cast<PValue>(A) & static_cast<PValue>(B)); \
    }                                                                                  \
    constexpr EnumType operator~(EnumType A)                                           \
    {                                                                                  \
        using PValue = std::underlying_type_t<EnumType>;                               \
        return static_cast<EnumType>(~static_cast<PValue>(A));                         \
    }                                                                                  \
    constexpr EnumType& operator|=(EnumType& A, EnumType B)                            \
    {                                                                                  \
        return A = A | B;                                                              \
    }                                                                                  \
    constexpr EnumType& operator&=(EnumType& A, EnumType B)                            \
    {                                                                                  \
        return A = A & B;                                                              \
    }                                                                                  \
    static_assert(std::is_enum_v<EnumType>)

class PEnumFlags
{
public:
    template <typename EnumType>
    static constexpr bool HasAny(EnumType Value, EnumType Flags)
    {
        return (Value & Flags) != EnumType{};
    }

    template <typename EnumType>
    static constexpr bool HasAll(EnumType Value, EnumType Flags)
    {
        return (Value & Flags) == Flags;
    }
};
