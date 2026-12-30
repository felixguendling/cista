#include "doctest.h"

#include <any>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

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

// The strings are too long for the inline storage of std::string. Every value
// that isn't destroyed is a leak (checked by the leak detection of the address
// sanitizer).
TEST_CASE("optional destroys its value") {
  auto const a_str = std::string(40U, 'a');
  auto const b_str = std::string(50U, 'b');

  // Copy assignment replaces the value, the source keeps its own.
  auto a = cista::optional<std::string>{a_str};
  auto const b = cista::optional<std::string>{b_str};
  a = b;
  CHECK(a.value() == b_str);
  CHECK(b.value() == b_str);

  // Move assignment.
  a = cista::optional<std::string>{a_str};
  CHECK(a.value() == a_str);

  // Assigning an empty optional.
  a = cista::optional<std::string>{};
  CHECK(!a.has_value());

  // From empty to a value and reset.
  a = b;
  CHECK(a.value() == b_str);
  a.reset();
  CHECK(!a.has_value());
}

TEST_CASE("optional self assignment keeps the value") {
  auto const str = std::string(40U, 'a');
  auto a = cista::optional<std::string>{str};
  auto& same = a;

  a = same;
  CHECK(a.value() == str);
  a = std::move(same);
  CHECK(a.value() == str);
}

struct optional_tree {
  int id_;
  std::vector<cista::optional<optional_tree>> children_;
};

// The assigned optional (2) is owned by the value that is destroyed (1).
TEST_CASE("optional assign a child of the value") {
  auto const make_tree = []() {
    auto t = cista::optional<optional_tree>{optional_tree{1, {}}};
    t->children_.emplace_back(optional_tree{2, {}});
    return t;
  };

  auto copied = make_tree();
  auto const& child = copied->children_[0];
  copied = child;
  CHECK(copied->id_ == 2);
  CHECK(copied->children_.empty());

  auto moved = make_tree();
  moved = std::move(moved->children_[0]);
  CHECK(moved->id_ == 2);
  CHECK(moved->children_.empty());
}

// std::any can hold a vector. So braces would create a vector with one entry
// (the original vector) instead of a copy.
TEST_CASE("optional copies a vector of any") {
  using any_vec = std::vector<std::any>;
  auto const v = any_vec{1, 2, 3};
  auto const a = cista::optional<any_vec>{v};
  auto const b = a;
  auto c = cista::optional<any_vec>{};
  c = a;
  CHECK(a->size() == 3U);
  CHECK(b->size() == 3U);
  CHECK(c->size() == 3U);
}

// Same rules as std::optional: the values are compared, and an empty optional
// is less than every value.
TEST_CASE("optional comparison") {
  auto const empty = cista::optional<int>{};
  auto const one = cista::optional<int>{1};
  auto const two = cista::optional<int>{2};

  // Both have a value, but not the same.
  CHECK(!(one == two));
  CHECK(one != two);
  CHECK(one < two);
  CHECK(one <= two);
  CHECK(two > one);
  CHECK(two >= one);

  // Same value.
  auto const also_one = one;
  CHECK(one == also_one);
  CHECK(!(one != also_one));
  CHECK(!(one < also_one));
  CHECK(one <= also_one);
  CHECK(one >= also_one);

  // Empty compared to a value and to another empty one.
  CHECK(empty != one);
  CHECK(empty < one);
  CHECK(empty <= one);
  CHECK(!(empty > one));
  CHECK(!(empty >= one));
  CHECK(empty == cista::optional<int>{});
  CHECK(empty <= cista::optional<int>{});
  CHECK(!(empty < cista::optional<int>{}));

  // Compared to a plain value and to nullopt.
  CHECK(two == 2);
  CHECK(two != 1);
  CHECK(1 < two);
  CHECK(empty == std::nullopt);
  CHECK(two != std::nullopt);

  // The conversion to bool tells if there is a value. It is explicit: otherwise
  // the number 1 (= has a value) could be used instead of the value.
  CHECK(static_cast<bool>(two));
  CHECK(!empty);
  CHECK(!std::is_convertible_v<cista::optional<int>, bool>);
}
