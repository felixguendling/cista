#pragma once

#include <type_traits>

namespace cista {

enum class mode {
  NONE = 0U,
  UNCHECKED = 1U << 0U,
  _RUNTIME_VERSION = 1U << 1U,
  WITH_VERSION [[deprecated("use WITH_STATIC_VERSION")]] = _RUNTIME_VERSION,
  WITH_INTEGRITY = 1U << 2U,
  SERIALIZE_BIG_ENDIAN = 1U << 3U,
  DEEP_CHECK = 1U << 4U,
  CAST = 1U << 5U,
  WITH_STATIC_VERSION = 1U << 6U,
  SKIP_INTEGRITY = 1U << 7U,
  SKIP_VERSION = 1U << 8U,
  // Deterministic output: padding is written as zero. (Except in a union: its
  // bytes are copied, because nobody knows which member is active.)
  ZERO_PADDING = 1U << 9U,
  WITH_SCHEMA_HASH = 1U << 10U,  // reflection builds only
  _CONST = 1U << 29U,
  _PHASE_II = 1U << 30U
};

constexpr mode operator|(mode const& a, mode const& b) noexcept {
  return mode{static_cast<std::underlying_type_t<mode>>(a) |
              static_cast<std::underlying_type_t<mode>>(b)};
}

constexpr mode operator&(mode const& a, mode const& b) noexcept {
  return mode{static_cast<std::underlying_type_t<mode>>(a) &
              static_cast<std::underlying_type_t<mode>>(b)};
}

constexpr bool is_mode_enabled(mode const in, mode const flag) noexcept {
  return (in & flag) == flag;
}

constexpr bool is_mode_disabled(mode const in, mode const flag) noexcept {
  return (in & flag) == mode::NONE;
}

}  // namespace cista
