#include "doctest.h"

#include <cstdint>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/reflection/for_each_field.h"
#include "cista/serialization.h"
#endif

namespace {

// The definition of arity: tries 1, 2, 3, ... initializers one by one.
template <typename T, std::size_t N = 1U>
constexpr std::size_t reference_arity() {
  if constexpr (cista::detail::takes_n_initializers<T, N>::value) {
    return reference_arity<T, N + 1U>();
  } else {
    return N - 1U;
  }
}

template <typename T, std::size_t Expected>
constexpr bool check() {
  static_assert(reference_arity<T>() == Expected);
  static_assert(cista::arity<T>() == Expected);
  static_assert(cista::arity<T const&>() == Expected);
  return true;
}

struct no_default {
  explicit no_default(int);
};

struct pair_t {
  int a;
  double b;
};

struct pair_with_no_default {
  int a;
  no_default b;
};

enum class color : std::uint8_t { RED };

struct m0 {};
struct m1 {
  int a;
};
struct m1_nested {
  pair_t a;
};
struct m1_empty {
  m0 a;
};
struct m1_array {
  int a[1];
};
struct m1_no_default {
  no_default a;
};
struct m2 {
  int a;
  std::string b;
};
struct m3 {
  int a;
  pair_t b;
  m0 c;
};
struct m4 {
  color a;
  int* b;
  std::unique_ptr<int> c;
  std::vector<std::string> d;
};
struct m5_defaults {
  int a{1};
  int b{2};
  std::string c{"c"};
  pair_t d{1, 2.0};
  int e{5};
};
struct m7 {
  int a, b, c, d, e, f, g;
};
struct m8 {
  int a, b, c, d, e, f, g, h;
};
struct m9 {
  int a, b, c, d, e, f, g, h, i;
};
struct array_first {
  int a[3];
  int b;
};
struct array_middle {
  int a;
  pair_t b[5];
  int c;
};
struct array_last {
  int a;
  char b[30];
};
struct array_2d {
  int a;
  int b[3][4];
  pair_t c;
};
struct array_of_arrays_in_struct {
  array_middle a;
  array_first b[2];
  int c;
};
struct std_array_member {
  int a;
  std::array<int, 7> b;
  int c;
};
struct reference_last {
  int a;
  std::reference_wrapper<int> b;
};
struct no_default_first {
  no_default a;
  int b;
  int c;
};
struct no_default_third {
  int a;
  int b;
  no_default c;
  int d;
};
struct no_default_nested {
  int a;
  pair_with_no_default b;
  int c;
};
struct cista_members {
  cista::offset::string a;
  cista::offset::vector<int> b;
  cista::offset::hash_map<int, int> c;
  cista::offset::ptr<int> d;
  cista::array<int, 3> e;
};
struct base {
  int a;
  int b;
};
struct derived : base {
  int c;
};
struct wide {
  int a[33];
  int b[31];
  pair_t c;
  int d;
};

// Not an aggregate, and its constructors leave a gap. (The first one does not
// take an int: MSVC could not choose between it and the copy constructor.)
struct constructor_gap {
  explicit constructor_gap(cista::detail::instance);
  constructor_gap(int, int);
  constructor_gap(int, int, int, int);
};
struct constructor_none {
  constructor_none();
  int a, b;
};

static_assert(check<m0, 0U>());
static_assert(check<m1, 1U>());
static_assert(check<m1_nested, 1U>());
static_assert(check<m1_empty, 1U>());
static_assert(check<m1_array, 1U>());
static_assert(check<m1_no_default, 1U>());
static_assert(check<m2, 2U>());
static_assert(check<m3, 3U>());
#if defined(_MSC_VER) && !defined(__clang__)
// MSVC does not initialize all of these members from an `instance`. The count
// is too low, but it is the one of the definition.
static_assert(cista::arity<m4>() == reference_arity<m4>());
#else
static_assert(check<m4, 4U>());
#endif
static_assert(check<m5_defaults, 5U>());
static_assert(check<m7, 7U>());
static_assert(check<m8, 8U>());
static_assert(check<m9, 9U>());
static_assert(check<array_first, 4U>());
static_assert(check<array_middle, 7U>());
static_assert(check<array_last, 31U>());
static_assert(check<array_2d, 14U>());
static_assert(check<array_of_arrays_in_struct, 4U>());
static_assert(check<std_array_member, 3U>());
static_assert(check<std::array<int, 6>, 6U>());
static_assert(check<int[5], 5U>());
static_assert(check<reference_last, 0U>());
static_assert(check<no_default_first, 3U>());
static_assert(check<no_default_third, 0U>());
static_assert(check<no_default_nested, 0U>());
static_assert(check<cista_members, 5U>());
static_assert(check<derived, 2U>());
static_assert(check<wide, 66U>());
static_assert(check<constructor_gap, 2U>());

// The copy constructor takes one initializer.
static_assert(cista::arity<constructor_none>() ==
              reference_arity<constructor_none>());

// Both sides of the limit up to which members are visited through a tuple.
struct s16 {
  int a, b, c, d, e, f, g, h, i, j, k, l, m, n, o;
  std::string p;
};
struct s17 {
  int a, b, c, d, e, f, g, h, i, j, k, l, m, n, o;
  std::string p;
  int q;
};

template <typename T>
void check_visit(std::size_t const n_members) {
  auto v = T{};
  v.p = "x";
  auto i = 0;
  cista::for_each_field(v, [&](auto& m) {
    if constexpr (std::is_same_v<std::decay_t<decltype(m)>, int>) {
      m = ++i;
    } else {
      m += std::to_string(++i);
    }
  });
  CHECK(i == static_cast<int>(n_members));
  CHECK(v.a == 1);
  CHECK(v.b == 2);
  CHECK(v.o == 15);
  CHECK(v.p == "x16");

  auto sum = 0;
  cista::for_each_ptr_field(std::as_const(v), [&](auto& m) {
    static_assert(
        std::is_const_v<std::remove_pointer_t<std::decay_t<decltype(m)>>>);
    if constexpr (std::is_same_v<std::decay_t<decltype(*m)>, int>) {
      sum = sum * 3 + *m;
    }
  });
  auto expected = 0;
  for (auto k = 1; k <= static_cast<int>(n_members); ++k) {
    expected = k == 16 ? expected : expected * 3 + k;
  }
  CHECK(sum == expected);

  static_assert(
      std::is_same_v<decltype(std::get<0>(cista::to_tuple(v))), int&>);
  CHECK(&std::get<15>(cista::to_tuple(v)) == &v.p);
}

}  // namespace

TEST_CASE("visit members through a tuple and directly") {
  check_visit<s16>(16U);
  check_visit<s17>(17U);
}
