//================================================================================================
// CanvasEnumFlags
//
// Bitwise operators and a test for enum class types whose enumerators are bit flags.
//================================================================================================

#pragma once
#include <type_traits>

//------------------------------------------------------------------------------------------------
// Bitwise operators for an enum class whose enumerators are bit flags.  Invoke at namespace
// scope, in the enum's own namespace, immediately after its declaration.
#define CANVAS_ENUM_FLAG_OPERATORS(E) \
    constexpr E operator|(E a, E b) noexcept { return E(std::underlying_type_t<E>(a) | std::underlying_type_t<E>(b)); } \
    constexpr E operator&(E a, E b) noexcept { return E(std::underlying_type_t<E>(a) & std::underlying_type_t<E>(b)); } \
    constexpr E operator^(E a, E b) noexcept { return E(std::underlying_type_t<E>(a) ^ std::underlying_type_t<E>(b)); } \
    constexpr E operator~(E a) noexcept { return E(~std::underlying_type_t<E>(a)); } \
    constexpr E &operator|=(E &a, E b) noexcept { return a = a | b; } \
    constexpr E &operator&=(E &a, E b) noexcept { return a = a & b; } \
    constexpr E &operator^=(E &a, E b) noexcept { return a = a ^ b; }

namespace Canvas
{

// True if any bit of mask is set in flags.
template <typename E>
constexpr bool HasAnyFlag(E flags, E mask) noexcept
{
    static_assert(std::is_enum_v<E>, "HasAnyFlag requires an enum type");
    return (std::underlying_type_t<E>(flags) & std::underlying_type_t<E>(mask)) != 0;
}

}
