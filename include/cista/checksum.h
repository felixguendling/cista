#pragma once

#include <string_view>

#include "cista/chunk.h"
#include "cista/hash.h"

namespace cista {

constexpr auto const kChecksumBlockSize = 512U * 1024U;  // 512kB

inline hash_t checksum(std::string_view s) {
  auto h = hash_t{BASE_HASH};
  chunk(kChecksumBlockSize, s.size(),
        [&](std::size_t const from, unsigned const size) {
          h = hash(s.substr(from, size), h);
        });
  return h;
}

}  // namespace cista
