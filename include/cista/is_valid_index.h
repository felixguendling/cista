#pragma once

#include <cstddef>
#include <algorithm>

#include "cista/strong.h"

namespace cista {

template <typename IndexVec>
bool is_valid_index(IndexVec const& index, std::size_t const size) {
  return index.empty() ||
         (std::is_sorted(begin(index), end(index)) &&
          static_cast<std::size_t>(to_idx(index.back())) <= size);
}

}  // namespace cista
