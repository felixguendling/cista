#include "doctest.h"

#include <utility>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/optional.h"
#endif

TEST_CASE("optional copy from non-const optional") {
  auto a = cista::optional<int>{5};
  auto b = a;
  CHECK(b.has_value());
  CHECK(b.value() == 5);

  auto f = cista::optional<bool>{false};
  auto g = f;
  CHECK(g.has_value());
  CHECK(!g.value());

  auto empty = cista::optional<int>{};
  auto copy = empty;
  CHECK(!copy.has_value());
}

TEST_CASE("optional copy and move") {
  auto const a = cista::optional<int>{5};
  auto b = a;
  CHECK(b.value() == 5);

  auto const c = std::move(b);
  CHECK(c.value() == 5);

  auto d = cista::optional<int>{};
  d = a;
  CHECK(d.value() == 5);
}

TEST_CASE("optional construct from value") {
  auto x = 7;
  auto const a = cista::optional<int>{x};
  CHECK(a.value() == 7);

  auto const b = cista::optional<std::pair<int, int>>{1, 2};
  CHECK(b.value() == std::pair{1, 2});
}
