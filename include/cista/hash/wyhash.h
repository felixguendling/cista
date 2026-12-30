#pragma once

#include <cinttypes>
#include <string_view>

#include "cista/force_inline.h"

namespace cista::wyhash {

constexpr auto const kSecret0 = std::uint64_t{0x2d358dccaa6c78a5U};
constexpr auto const kSecret1 = std::uint64_t{0x8bb84b93962eacc9U};
constexpr auto const kSecret2 = std::uint64_t{0x4b33a62ed433d4a3U};
constexpr auto const kSecret3 = std::uint64_t{0x4d5a2da51de1aa47U};

struct product {
  std::uint64_t low_, high_;
};

constexpr product multiply(std::uint64_t const a,
                           std::uint64_t const b) noexcept {
#ifdef __SIZEOF_INT128__
  __extension__ using uint128 = unsigned __int128;
  auto const r = static_cast<uint128>(a) * b;
  return {static_cast<std::uint64_t>(r), static_cast<std::uint64_t>(r >> 64U)};
#else
  constexpr auto const kLow = std::uint64_t{0xFFFFFFFFU};
  auto const ha = a >> 32U, la = a & kLow;
  auto const hb = b >> 32U, lb = b & kLow;
  auto const m0 = ha * lb, m1 = hb * la, l = la * lb;
  auto const t = l + (m0 << 32U);
  auto const low = t + (m1 << 32U);
  auto const carry = (t < l ? 1U : 0U) + (low < t ? 1U : 0U);
  return {low, ha * hb + (m0 >> 32U) + (m1 >> 32U) + carry};
#endif
}

constexpr std::uint64_t mix(std::uint64_t const a,
                            std::uint64_t const b) noexcept {
  auto const r = multiply(a, b);
  return r.low_ ^ r.high_;
}

constexpr std::uint64_t byte(char const* p, std::size_t const i) noexcept {
  return static_cast<std::uint64_t>(static_cast<std::uint8_t>(p[i]));
}

constexpr std::uint64_t read3(char const* p, std::size_t const n) noexcept {
  return (byte(p, 0U) << 16U) | (byte(p, n >> 1U) << 8U) | byte(p, n - 1U);
}

CISTA_FORCE_INLINE constexpr std::uint64_t read4(char const* p) noexcept {
  return byte(p, 0U) | (byte(p, 1U) << 8U) | (byte(p, 2U) << 16U) |
         (byte(p, 3U) << 24U);
}

CISTA_FORCE_INLINE constexpr std::uint64_t read8(char const* p) noexcept {
  return byte(p, 0U) | (byte(p, 1U) << 8U) | (byte(p, 2U) << 16U) |
         (byte(p, 3U) << 24U) | (byte(p, 4U) << 32U) | (byte(p, 5U) << 40U) |
         (byte(p, 6U) << 48U) | (byte(p, 7U) << 56U);
}

constexpr std::uint64_t hash(std::string_view s, std::uint64_t h) noexcept {
  auto p = s.data();
  auto n = s.size();
  auto a = std::uint64_t{0U}, b = std::uint64_t{0U};
  h ^= mix(h ^ kSecret0, kSecret1);
  if (n > 16U) {
    if (n >= 48U) {
      auto h1 = h, h2 = h;
      for (; n >= 48U; n -= 48U, p += 48U) {
        h = mix(read8(p) ^ kSecret1, read8(p + 8U) ^ h);
        h1 = mix(read8(p + 16U) ^ kSecret2, read8(p + 24U) ^ h1);
        h2 = mix(read8(p + 32U) ^ kSecret3, read8(p + 40U) ^ h2);
      }
      h ^= h1 ^ h2;
    }
    for (; n > 16U; n -= 16U, p += 16U) {
      h = mix(read8(p) ^ kSecret1, read8(p + 8U) ^ h);
    }
    auto const end = s.data() + s.size();
    a = read8(end - 16U);
    b = read8(end - 8U);
  } else if (n >= 4U) {
    auto const mid = (n >> 3U) << 2U;
    a = (read4(p) << 32U) | read4(p + mid);
    b = (read4(p + n - 4U) << 32U) | read4(p + n - 4U - mid);
  } else if (n > 0U) {
    a = read3(p, n);
  }
  auto const r = multiply(a ^ kSecret1, b ^ h);
  return mix(r.low_ ^ kSecret0 ^ s.size(), r.high_ ^ kSecret1);
}

}  // namespace cista::wyhash
