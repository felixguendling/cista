#pragma once

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "cista/checksum.h"
#include "cista/force_inline.h"
#include "cista/offset_t.h"
#include "cista/serialized_size.h"
#include "cista/verify.h"

namespace cista {

using byte_buf = std::vector<std::uint8_t>;

template <typename Buf = byte_buf>
struct buf {
  buf() = default;
  explicit buf(Buf&& buf) : buf_{std::forward<Buf>(buf)} {}

  std::uint8_t* addr(offset_t const offset) noexcept {
    return (&buf_[0U]) + offset;
  }
  std::uint8_t* base() noexcept { return &buf_[0U]; }

  std::uint64_t checksum(offset_t const start = 0U) const noexcept {
    return cista::checksum(std::string_view{
        reinterpret_cast<char const*>(&buf_[static_cast<std::size_t>(start)]),
        buf_.size() - static_cast<std::size_t>(start)});
  }

  template <typename T>
  CISTA_FORCE_INLINE void write(std::size_t const pos, T const& val) {
    verify(buf_.size() >= pos + serialized_size<T>(), "out of bounds write");
    std::memcpy(&buf_[pos], &val, serialized_size<T>());
  }

  CISTA_FORCE_INLINE offset_t write(void const* ptr,
                                    std::size_t const num_bytes,
                                    std::size_t alignment = 0U) {
    auto start = static_cast<offset_t>(size());
    if (alignment > 1U && start != 0) {
      auto const unaligned = reinterpret_cast<std::uintptr_t>(addr(start));
      start += static_cast<offset_t>((~unaligned + 1U) & (alignment - 1U));
    }

    buf_.resize(static_cast<std::size_t>(start) + num_bytes);
    std::memcpy(addr(start), ptr, num_bytes);

    return start;
  }

  std::uint8_t& operator[](std::size_t const i) noexcept { return buf_[i]; }
  std::uint8_t const& operator[](std::size_t const i) const noexcept {
    return buf_[i];
  }
  std::size_t size() const noexcept { return buf_.size(); }
  void reset() { buf_.resize(0U); }
  void reserve(std::size_t const num_bytes) { buf_.reserve(num_bytes); }

  Buf buf_;
};

template <typename Buf>
buf(Buf&&) -> buf<Buf>;

}  // namespace cista
