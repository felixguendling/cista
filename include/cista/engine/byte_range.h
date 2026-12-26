#pragma once

#include <cstddef>

namespace cista::detail {

// The bytes [offset_, offset_ + size_) of an object.
struct byte_range {
  constexpr bool contains(std::size_t const x) const noexcept {
    return x >= offset_ && x < offset_ + size_;
  }

  std::size_t offset_;
  std::size_t size_;
};

}  // namespace cista::detail
