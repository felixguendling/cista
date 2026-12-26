#include "shared.h"

namespace mixed {

constexpr auto const MODE = cista::mode::WITH_VERSION |
                            cista::mode::WITH_INTEGRITY |
                            cista::mode::ZERO_PADDING;

std::vector<std::uint8_t> serialize_reflection() {
  root r{};
  fill(r);
  return cista::serialize<MODE>(r);
}

bool load_reflection(std::vector<std::uint8_t> b) {
  auto const* r = cista::deserialize<root, MODE | cista::mode::DEEP_CHECK>(b);
  return r->id == 42U && r->v.size() == 2U && r->p == r->u.get() &&
         r->m.at("k") == 3;
}

}  // namespace mixed
