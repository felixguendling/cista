#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/offset_ptr.h"
#endif

TEST_CASE("offset ptr to void test") {
  auto const a = 77;
  auto const ptr = cista::offset_ptr<void>{&a};
  auto const null = cista::offset_ptr<void>{nullptr};
  CHECK(*reinterpret_cast<int const*>(ptr.get()) == 77);
  CHECK(!static_cast<bool>(null));
  CHECK(static_cast<bool>(ptr));
}

// The postfix operators change the pointer and return its previous value.
TEST_CASE("offset ptr postfix increment and decrement") {
  int const a[] = {1, 2, 3};
  auto p = cista::offset_ptr<int const>{&a[0]};

  auto const first = p++;
  CHECK(*first == 1);
  CHECK(*p == 2);
  CHECK(*p++ == 2);
  CHECK(*p == 3);

  auto const last = p--;
  CHECK(*last == 3);
  CHECK(*p == 2);
}
