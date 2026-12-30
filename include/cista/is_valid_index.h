#pragma once

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <limits>

#include "cista/strong.h"
#include "cista/verify.h"

namespace cista {

template <typename IndexVec>
bool is_valid_index(IndexVec const& index, std::size_t const size) {
  return index.empty() ||
         (std::is_sorted(begin(index), end(index)) &&
          static_cast<std::size_t>(to_idx(index.back())) <= size);
}

template <typename Index>
Index to_index(std::uint64_t const n, std::uint64_t const n_added = 0U) {
  constexpr auto const kMax =
      static_cast<std::uint64_t>(std::numeric_limits<base_t<Index>>::max());
  verify(n <= kMax && n_added <= kMax - n, "too many entries for index type");
  return static_cast<Index>(n + n_added);
}

}  // namespace cista
