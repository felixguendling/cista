#include <sstream>
#include <string>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/reflection/printable.h"
#endif

namespace {

enum class Color : int { RED, BLUE, GREEN };

struct a {
  CISTA_PRINTABLE(a, )
  int i_ = 1;
  int j_ = 2;
  double d_ = 100.0;
  std::string s_ = "hello world";
  Color c_ = Color::BLUE;
};

struct one_element {
  CISTA_PRINTABLE(one_element, "x")
  int x_[1] = {7};
};

#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS
struct arrays {
  CISTA_PRINTABLE(arrays, )
  int i_[3] = {7, 8, 9};
  Color c_[2] = {Color::BLUE, Color::GREEN};
  int n_[2][2] = {{1, 2}, {3, 4}};
  char text_[8] = "abc";
  char full_[3] = {'x', 'y', 'z'};  // no zero at the end
};
#endif

#if CISTA_HAS_REFLECTION
struct named_arrays {
  CISTA_PRINTABLE_NAMED(named_arrays)
  int i_[2] = {7, 8};
  char text_[4] = "abc";
};
#endif

}  // namespace

TEST_CASE("printable") {
  a instance;
  std::stringstream ss;
  ss << instance;
  CHECK(ss.str() == "{1, 2, 100, hello world, 1}");
}

TEST_CASE("printable: C arrays are printed by value") {
  auto const print = [](auto const& x) {
    auto ss = std::stringstream{};
    ss << x;
    return ss.str();
  };
  CHECK(print(one_element{}) == "{x=[7]}");
#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS
  CHECK(print(arrays{}) == "{[7, 8, 9], [1, 2], [[1, 2], [3, 4]], abc, xyz}");
#endif
#if CISTA_HAS_REFLECTION
  CHECK(print(named_arrays{}) == "{i_=[7, 8], text_=abc}");
#endif
}
