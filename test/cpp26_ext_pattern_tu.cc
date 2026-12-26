// The documented cista_members() pattern for a type with a base
// (test/inherited_derived_test.cc). test/cpp26_reflection_test.cc defines the
// same type as an extension type ([[=cista::attr::reflect]]) and checks that
// the type hash and the bytes are the same. Both live in an
// anonymous namespace, so that their canonical names are equal and the two
// definitions do not clash.

#include <cstdint>
#include <tuple>
#include <vector>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/serialization.h"
#endif

namespace {
struct pattern_parent {
  auto cista_members() { return std::tie(x_, y_); }
  std::int32_t x_, y_;
};
struct pattern_child : pattern_parent {
  auto cista_members() {
    return std::tie(*static_cast<pattern_parent*>(this), z_);
  }
  std::int64_t z_;
};
}  // namespace

cista::hash_t ext_pattern_type_hash_members() {
  return cista::type_hash<pattern_child>();
}

std::vector<std::uint8_t> ext_pattern_bytes_members() {
  auto c = pattern_child{};
  c.x_ = 1;
  c.y_ = 2;
  c.z_ = 3;
  return cista::serialize(c);
}
