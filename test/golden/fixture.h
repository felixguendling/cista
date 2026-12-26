#pragma once

// Golden compatibility corpus: representative types and values.
//
// The committed files next to this header (hashes.txt, buffers.bin) were
// generated with the C++17 legacy backend before any reflection work. Every
// backend must reproduce them exactly (see test/golden_test.cc).
//
// Rules for this file:
// - Never change an existing type or value: that changes the corpus.
// - New types go at the end of a list and need new golden files.
// - Values are written in place into zeroed storage so that the bytes that
//   carry no data are deterministic (see golden_test.cc).

#include <chrono>
#include <cstdint>
#include <cstring>
#include <tuple>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/serialization.h"
#endif

namespace golden {

enum class color : std::uint8_t { red, green, blue };
enum unscoped_e { ue_a = 1, ue_b = 7 };

namespace {
enum class anon_e : std::int16_t { x = -3, y = 5 };
}  // namespace

template <typename T>
struct tmpl_holder {
  enum class nested_e : std::uint32_t { p = 1, q = 2 };
  T v;
};

struct tag_a {};

// Unused hash map slots hold whatever malloc returned (glibc's tcache does
// not honour M_PERTURB). Zero them so that the bytes are deterministic.
template <typename Map>
void zero_unused_slots(Map& m) {
  for (auto i = 0U; i != m.capacity_; ++i) {
    if (!Map::is_full(m.ctrl_[i])) {
      std::memset(static_cast<void*>(&m.entries_[i]), 0,
                  sizeof(typename Map::entry_t));
    }
  }
}

}  // namespace golden

#define GOLDEN_NS raw
#include "fixture_types.inc"
#undef GOLDEN_NS

#define GOLDEN_NS offset
#include "fixture_types.inc"
#undef GOLDEN_NS
