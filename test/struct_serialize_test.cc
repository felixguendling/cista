#include "doctest.h"

#include <cstdio>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/mmap.h"
#include "cista/serialization.h"
#endif

TEST_CASE("struct serialization") {
  struct serialize_me {
    int a_{0};
    struct inner {
      int b_{0};
      int c_{0};
      cista::raw::string d_;
    } j_;
  };

  cista::byte_buf buf;

  {
    serialize_me obj{1, {2, 3, cista::raw::string{"testtes"}}};
    buf = cista::serialize(obj);
  }  // EOL obj

  CHECK(buf.size() == sizeof(serialize_me));

  auto const serialized =
      cista::deserialize<serialize_me>(&buf[0], &buf[0] + buf.size());
  CHECK(serialized->a_ == 1);
  CHECK(serialized->j_.b_ == 2);
  CHECK(serialized->j_.c_ == 3);
  CHECK(serialized->j_.d_ == cista::raw::string{"testtes"});
}

struct alignas(16) aligned_16 {
  double x_, y_;
};

template <cista::mode Mode>
void check_aligned_16() {
  constexpr auto const FILENAME = "struct_serialize_aligned_16.bin";

  // A memory mapped file is always aligned. The memory of a std::vector isn't:
  // malloc on 32bit Windows only guarantees 8 bytes.
  {
    auto mem = cista::buf<cista::mmap>{cista::mmap{FILENAME}};
    auto const value = aligned_16{1.5, 2.5};
    cista::serialize<Mode>(mem, value);

    auto const* s = cista::deserialize<aligned_16, Mode>(
        mem.base(), mem.base() + mem.size());
    CHECK(s->x_ == 1.5);
    CHECK(s->y_ == 2.5);
  }

  CHECK(std::remove(FILENAME) == 0);
}

// The version and the check sum have 8 bytes each. With only one of them, there
// are 8 bytes of padding between the header and a value with 16 byte alignment.
TEST_CASE("load a value with a larger alignment than the header size") {
  using cista::mode;
  check_aligned_16<mode::NONE>();
  check_aligned_16<mode::WITH_STATIC_VERSION>();
  check_aligned_16<mode::WITH_INTEGRITY>();
  check_aligned_16<mode::WITH_STATIC_VERSION | mode::WITH_INTEGRITY>();
  check_aligned_16<mode::WITH_STATIC_VERSION | mode::UNCHECKED>();
}
