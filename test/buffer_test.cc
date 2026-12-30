#include "doctest.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/buffer.h"
#include "cista/containers.h"
#include "cista/serialization.h"
#endif

namespace data = cista::offset;

TEST_CASE("buffer: resize and reserve keep the content") {
  auto b = cista::buffer{"abc", 3U};

  // Has to allocate new memory: the first three bytes are copied.
  b.resize(1000U);
  CHECK(b.size() == 1000U);
  CHECK(std::memcmp(b.data(), "abc", 3U) == 0);

  // Enough memory: neither reserve nor resize move the data.
  b.reserve(2000U);
  auto const* const memory = b.data();
  CHECK(b.size() == 1000U);
  b.resize(0U);
  b.resize(2000U);
  CHECK(b.data() == memory);
  CHECK(std::memcmp(b.data(), "abc", 3U) == 0);
}

TEST_CASE("buffer: can be used again after it was moved") {
  auto a = cista::buffer{"abc", 3U};

  // Move constructor: b owns the memory now, a is empty and has to allocate new
  // memory.
  auto b = std::move(a);
  CHECK(a.size() == 0U);
  a.resize(2U);
  std::memcpy(a.data(), "xy", 2U);
  CHECK(b.size() == 3U);
  CHECK(std::memcmp(b.data(), "abc", 3U) == 0);

  // Move assignment: b frees "abc" and owns "xy", a is empty again.
  b = std::move(a);
  a.resize(1U);
  a[0U] = 'z';
  CHECK(b.size() == 2U);
  CHECK(std::memcmp(b.data(), "xy", 2U) == 0);
}

TEST_CASE("buffer: serialize different values into the same buffer") {
  struct entry {
    std::uint32_t id_;
    data::string name_;
  };
  using entries = data::vector<entry>;

  auto buf = cista::buf<cista::buffer>{};
  // Bigger and smaller values: the buffer has to grow in some rounds and
  // contains more bytes than needed from the round before in others.
  for (auto const n : {1U, 100U, 2U, 5000U, 3U}) {
    auto e = entries{};
    for (auto i = 0U; i != n; ++i) {
      e.emplace_back(
          entry{i, data::string{"a name that is too long to be stored inline " +
                                std::to_string(i)}});
    }

    buf.reset();
    cista::serialize(buf, e);
    CHECK(buf.size() == cista::serialize(e).size());

    auto const* const loaded = cista::deserialize<entries>(buf.buf_);
    REQUIRE(loaded->size() == n);
    for (auto i = 0U; i != n; ++i) {
      CHECK((*loaded)[i].id_ == i);
      CHECK((*loaded)[i].name_ == e[i].name_);
    }
  }
}
