#pragma once

// A type serialized by two translation units that are built with different
// backends and linked into one program.

#include <cstdint>
#include <vector>

#include "cista/serialization.h"

namespace mixed {

namespace data = cista::offset;

struct inner {
  std::int32_t a;
  data::string s;
};

struct root {
  std::uint64_t id;
  data::vector<inner> v;
  data::hash_map<data::string, std::int32_t> m;
  data::unique_ptr<inner> u;
  data::ptr<inner> p;
};

inline void fill(root& r) {
  r.id = 42U;
  r.v.push_back(inner{1, "one"});
  r.v.push_back(inner{2, "two, which is long enough for the heap"});
  r.m.emplace("k", 3);
  r.u = data::make_unique<inner>(inner{4, "four"});
  r.p = r.u.get();
}

std::vector<std::uint8_t> serialize_reflection();
std::vector<std::uint8_t> serialize_fallback();
bool load_reflection(std::vector<std::uint8_t>);
bool load_fallback(std::vector<std::uint8_t>);

}  // namespace mixed
