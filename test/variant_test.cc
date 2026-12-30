#include "doctest.h"

#include <any>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/variant.h"
#include "cista/mmap.h"
#include "cista/serialization.h"
#include "cista/targets/file.h"
#endif

namespace data = cista::offset;

namespace variant_test {
enum entry_idx_t {
  A_DEFAULT_CTOR,
  A_COPY_CTOR,
  A_MOVE_CTOR,
  A_MOVE_ASSIGN,
  A_COPY_ASSIGN,
  A_DTOR,
  B_DEFAULT_CTOR,
  B_COPY_CTOR,
  B_MOVE_CTOR,
  B_MOVE_ASSIGN,
  B_COPY_ASSIGN,
  B_DTOR,
  NUM_ENTRIES
};
static std::array<int, NUM_ENTRIES> entries;

struct a {
  a() { ++entries[A_DEFAULT_CTOR]; }
  a(a const&) { ++entries[A_COPY_CTOR]; }
  a(a&&) { ++entries[A_MOVE_CTOR]; }
  a& operator=(a&&) {
    ++entries[A_MOVE_ASSIGN];
    return *this;
  }
  a& operator=(a const&) {
    ++entries[A_COPY_ASSIGN];
    return *this;
  }
  ~a() { ++entries[A_DTOR]; }
};

struct b {
  b() { ++entries[B_DEFAULT_CTOR]; }
  b(b const&) { ++entries[B_COPY_CTOR]; }
  b(b&&) { ++entries[B_MOVE_CTOR]; }
  b& operator=(b&&) {
    ++entries[B_MOVE_ASSIGN];
    return *this;
  }
  b& operator=(b const&) {
    ++entries[B_COPY_ASSIGN];
    return *this;
  }
  ~b() { ++entries[B_DTOR]; }
};

template <std::size_t... I>
void check_apply(std::index_sequence<I...>) {
  using variant_t = data::variant<std::integral_constant<std::size_t, I>...>;
  auto const check = [](auto alternative) {
    auto v = variant_t{alternative};
    CHECK(v.apply([](auto const& el) { return el.value; }) ==
          alternative.value);
  };
  (check(std::integral_constant<std::size_t, I>{}), ...);
}

}  // namespace variant_test

using namespace variant_test;

TEST_CASE("variant apply dispatch boundaries") {
  SUBCASE("16 alternatives") { check_apply(std::make_index_sequence<16>{}); }
  SUBCASE("17 alternatives") { check_apply(std::make_index_sequence<17>{}); }
  SUBCASE("32 alternatives") { check_apply(std::make_index_sequence<32>{}); }
  SUBCASE("33 alternatives") { check_apply(std::make_index_sequence<33>{}); }
}

TEST_CASE("variant basic methods") {
  data::variant<a, b> v{a{}}, u{b{}};

  CHECK(entries == std::array<int, NUM_ENTRIES>{1, 0, 1, 0, 0, 1,  //
                                                1, 0, 1, 0, 0, 1});
  entries = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

  v.apply(
      [](auto&& e) { CHECK(std::is_same_v<std::decay_t<decltype(e)>, a>); });
  CHECK(entries == std::array<int, NUM_ENTRIES>{0, 0, 0, 0, 0, 0,  //
                                                0, 0, 0, 0, 0, 0});
  // The new value is created first (in a temporary) and then moved into the
  // variant. So there is one more move and one more destructor call for b.
  v = b{};
  CHECK(entries == std::array<int, NUM_ENTRIES>{0, 0, 0, 0, 0, 1,  //
                                                1, 0, 2, 0, 0, 2});
  entries = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

  v.apply(
      [](auto&& e) { CHECK(std::is_same_v<std::decay_t<decltype(e)>, b>); });
  CHECK(entries == std::array<int, NUM_ENTRIES>{0, 0, 0, 0, 0, 0,  //
                                                0, 0, 0, 0, 0, 0});

  v = a{};
  CHECK(entries == std::array<int, NUM_ENTRIES>{1, 0, 2, 0, 0, 2,  //
                                                0, 0, 0, 0, 0, 1});
  entries = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

  v.apply(
      [](auto&& e) { CHECK(std::is_same_v<std::decay_t<decltype(e)>, a>); });
  CHECK(entries == std::array<int, NUM_ENTRIES>{0, 0, 0, 0, 0, 0,  //
                                                0, 0, 0, 0, 0, 0});

  v = u;
  v.apply(
      [](auto&& e) { CHECK(std::is_same_v<std::decay_t<decltype(e)>, b>); });
  CHECK(entries == std::array<int, NUM_ENTRIES>{0, 0, 0, 0, 0, 1,  //
                                                0, 1, 1, 0, 0, 1});
  entries = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

  v = a{};
  u = b{};
  entries = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

  v.swap(u);
  CHECK(entries == std::array<int, NUM_ENTRIES>{0, 0, 2, 0, 0, 2,  //
                                                0, 0, 3, 0, 0, 3});

  v = a{};
  u = a{};
  entries = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  v.swap(u);
  CHECK(entries == std::array<int, NUM_ENTRIES>{0, 0, 1, 2, 0, 1,  //
                                                0, 0, 0, 0, 0, 0});
}

TEST_CASE("variant comparison") {
  data::variant<int, std::string> v{1}, u{std::string{"hello"}};
  static_assert(cista::variant_size_v<decltype(v)> == 2);

  CHECK(v.index() == 0);
  CHECK(u.index() == 1);
  CHECK(cista::holds_alternative<int>(v));
  CHECK(cista::holds_alternative<std::string>(u));

  CHECK(u > v);
  CHECK(v < u);
  CHECK(u >= v);
  CHECK(v <= u);
  CHECK(v != u);
  CHECK(!(v == u));

  u = 0;
  CHECK(u < v);
  CHECK(v > u);
  CHECK(v >= u);
  CHECK(u <= v);
  CHECK(v != u);
  CHECK(!(v == u));

  CHECK(10 == (v.emplace<int>(0) = 10));
  CHECK(20 == (v.emplace<0>(0) = 20));

  v = 0;
  CHECK(!(u < v));
  CHECK(!(v > u));
  CHECK(v >= u);
  CHECK(u <= v);
  CHECK(v == u);
  CHECK(!(v != u));
}

TEST_CASE("variant get") {
  data::variant<int, std::string> v{1}, u{std::string{"hello"}};

  CHECK(cista::get_if<0>(u) == nullptr);
  CHECK(cista::get_if<1>(v) == nullptr);
  CHECK(*cista::get_if<0>(v) == 1);
  CHECK(*cista::get_if<1>(u) == std::string{"hello"});

  v.swap(u);

  CHECK(std::get<int>(u) == 1);
  CHECK(std::get<std::string>(v) == "hello");
  CHECK(std::get<0>(u) == 1);
  CHECK(std::get<1>(v) == "hello");
}

TEST_CASE("variant get const") {
  data::variant<int, std::string> const v{1}, u{std::string{"hello"}};

  CHECK(cista::get_if<0>(u) == nullptr);
  CHECK(cista::get_if<1>(v) == nullptr);
  CHECK(*cista::get_if<0>(v) == 1);
  CHECK(*cista::get_if<1>(u) == std::string{"hello"});

  CHECK(std::get<int>(v) == 1);
  CHECK(std::get<std::string>(u) == "hello");
  CHECK(std::get<0>(v) == 1);
  CHECK(std::get<1>(u) == "hello");
}

TEST_CASE("variant serialization") {
  namespace data = cista::offset;
  constexpr auto const MODE =  // opt. versioning + check sum
      cista::mode::WITH_VERSION | cista::mode::WITH_INTEGRITY;

  struct pos {
    int x, y;
  };
  using property = data::variant<data::string, std::int64_t>;
  using pos_map =  // Automatic deduction of hash & equality
      data::hash_map<data::vector<pos>, data::hash_set<property>>;

  {  // Serialize.
    auto positions = pos_map{
        {{{1, 2}, {3, 4}},
         {property{data::string{"hello"}}, property{std::int64_t{123}}}},
        {{{5, 6}, {7, 8}},
         {property{std::int64_t{456}}, property{data::string{"world"}}}}};
    cista::buf mmap{cista::mmap{"data"}};
    cista::serialize<MODE>(mmap, positions);
  }

  // Deserialize.
  auto b = cista::file("data", "r").content();
  auto positions = cista::deserialize<pos_map, MODE>(b);

  // Check.
  CHECK(positions->size() == 2);
  auto const one = positions->find(pos_map::key_type{{1, 2}, {3, 4}});
  auto const two = positions->find(pos_map::key_type{{5, 6}, {7, 8}});
  CHECK(one != positions->end());
  CHECK(two != positions->end());
  CHECK(one->second.find(property{data::string{"hello"}}) != end(one->second));
  CHECK(two->second.find(property{std::int64_t{456}}) != end(two->second));
}

TEST_CASE("variant get_if") {
  namespace CISTA = cista::offset;
  struct Test;

  using Variant =
      CISTA::variant<bool, std::int64_t, std::uint64_t, double, CISTA::string,
                     CISTA::unique_ptr<int>, CISTA::unique_ptr<Test>>;

  struct Test : public CISTA::vector<Variant> {};

  auto t1 = Variant{true};
  auto const result = cista::get_if<bool>(t1);
  REQUIRE(result != nullptr);
  CHECK(*result == true);

  auto const t2 = Variant{CISTA::string{"hello test test test test"}};
  auto const str = cista::get_if<CISTA::string>(t2);
  REQUIRE(str != nullptr);
  CHECK(*str == "hello test test test test");
}

TEST_CASE("variant assign lvalue to same alternative") {
  using variant = cista::variant<int, data::string>;

  auto v = variant{1};
  auto i = 2;
  v = i;
  CHECK(cista::get<int>(v) == 2);

  auto const ci = 3;
  v = ci;
  CHECK(cista::get<int>(v) == 3);

  auto a = variant{data::string{"a long string on the heap"}};
  auto const b = variant{data::string{"another long string on the heap"}};
  a = b;
  CHECK(a == b);
  CHECK(cista::get<data::string>(b) == "another long string on the heap");

  auto s = data::string{"yet another long string on the heap"};
  a = s;
  CHECK(cista::get<data::string>(a) == s);
  CHECK(s == "yet another long string on the heap");

  a = std::move(s);
  CHECK(cista::get<data::string>(a) == "yet another long string on the heap");

  auto const& self = a;
  a = self;
  CHECK(cista::get<data::string>(a) == "yet another long string on the heap");
}

TEST_CASE("std visit") {
  std::visit(
      [](auto&& x) {
        if constexpr (std::is_same_v<int, std::decay_t<decltype(x)>>) {
          CHECK(true);
        } else {
          CHECK(false);
        }
      },
      cista::variant<int, float>{1});

  auto v = cista::variant<int, float>{1};
  std::visit([](auto& x) { x += 1; }, v);
  CHECK(std::visit([](auto x) { return static_cast<int>(x); }, v) == 2);
}

// A default constructed variant has no value. Two of them are equal. Compared
// to a variant with a value, it is greater (its index is the largest one).
TEST_CASE("variant without value") {
  using var = cista::variant<int, std::string>;
  auto const long_str = std::string(40U, 'a');
  auto const empty = var{};
  auto const other = var{};
  auto const one = var{1};

  CHECK(empty == other);
  CHECK(!(empty != other));
  CHECK(!(empty < other));
  CHECK(!(empty > other));
  CHECK(empty <= other);
  CHECK(empty >= other);
  CHECK(empty != one);
  CHECK(one < empty);
  CHECK(empty.hash() == other.hash());
  CHECK(empty.hash() != one.hash());

  // Copy and move construction.
  auto copy = empty;
  CHECK(!copy.valid());
  auto const moved = std::move(copy);
  CHECK(!moved.valid());

  // Assignment destroys the old value (checked by the leak detection of the
  // address sanitizer).
  auto a = var{long_str};
  a = empty;
  CHECK(!a.valid());
  a = long_str;
  CHECK(cista::get<std::string>(a) == long_str);
  a = var{};
  CHECK(!a.valid());

  // Swap: both without value, then only one of them.
  auto b = var{};
  a.swap(b);
  CHECK(!a.valid());
  CHECK(!b.valid());
  b = long_str;
  a.swap(b);
  CHECK(cista::get<std::string>(a) == long_str);
  CHECK(!b.valid());
}

// std::any can hold a vector. So braces would create a vector with one entry
// (the original vector) instead of a copy.
TEST_CASE("variant copies a vector of any") {
  using any_vec = std::vector<std::any>;
  auto const v = any_vec{1, 2, 3};

  auto assigned = cista::variant<int, any_vec>{1};
  assigned = v;
  CHECK(cista::get<any_vec>(assigned).size() == 3U);

  auto emplaced = cista::variant<int, any_vec>{1};
  CHECK(emplaced.emplace<any_vec>(v).size() == 3U);
  CHECK(emplaced.emplace<1U>(v).size() == 3U);
}

// The assigned string is owned by the vector that is destroyed by the
// assignment. The strings are too long for the inline storage of std::string.
TEST_CASE("variant assign a child of the value") {
  using var = cista::variant<std::string, std::vector<std::string>>;
  auto const str = std::string(40U, 'a');

  auto copied = var{std::vector<std::string>{str}};
  copied = cista::get<std::vector<std::string>>(copied)[0];
  CHECK(cista::get<std::string>(copied) == str);

  auto moved = var{std::vector<std::string>{str}};
  moved = std::move(cista::get<std::vector<std::string>>(moved)[0]);
  CHECK(cista::get<std::string>(moved) == str);
}

struct throws_on_copy {
  explicit throws_on_copy(int const i) : i_{i} {
    if (i == 0) {
      throw std::runtime_error{"constructor"};
    }
  }
  throws_on_copy(throws_on_copy const& o) : i_{0} {
    if (o.i_ != 0) {
      throw std::runtime_error{"copy"};
    }
  }
  throws_on_copy(throws_on_copy&&) = default;
  throws_on_copy& operator=(throws_on_copy const&) = default;
  throws_on_copy& operator=(throws_on_copy&&) = default;
  ~throws_on_copy() { CHECK(i_ != 0); }
  int i_;
};

// The destructor checks that it is only called for objects that were created.
TEST_CASE("variant exception while setting a new value") {
  using var = cista::variant<std::string, throws_on_copy>;
  auto const str = std::string(40U, 'a');
  auto const x = throws_on_copy{1};

  // Assignment: the copy fails before the old value is destroyed.
  auto v = var{str};
  CHECK_THROWS(v = x);
  CHECK(cista::get<std::string>(v) == str);

  // emplace creates the new value in place. So the old value is already
  // destroyed, and the variant has no value (like std::variant).
  CHECK_THROWS(v.emplace<throws_on_copy>(0));
  CHECK(!v.valid());
  v = str;
  CHECK_THROWS(v.emplace<1U>(0));
  CHECK(!v.valid());

  // It can be used again.
  v = throws_on_copy{2};
  CHECK(cista::get<throws_on_copy>(v).i_ == 2);
}
