#include "doctest.h"

#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/reflection/for_each_field.h"
#endif

struct a {
  static constexpr auto const id = 77;
  int i_ = 1;
  int j_ = 2;
  double d_ = 100.0;
  std::string s_ = "hello world";
};

struct ignore {};

template <typename T>
std::vector<std::string> encode(T&& m) {
  using Type = std::decay_t<T>;
  std::vector<std::string> fields = {std::to_string(Type::id)};
  std::stringstream ss;
  cista::for_each_field(m, [&](auto&& f) {
    if constexpr (!std::is_same_v<cista::decay_t<decltype(f)>, ignore>) {
      ss << f;
      fields.emplace_back(ss.str());
      ss.str("");
    }
  });
  return fields;
}

TEST_CASE("for_each_field") {
  a instance;
  cista::for_each_field(instance, [](auto&& m) { m = {}; });
  CHECK(instance.i_ == 0);
  CHECK(instance.j_ == 0);
  CHECK(instance.d_ == 0.0);
  CHECK(instance.s_ == "");
  CHECK(std::vector<std::string>({"77", "0", "0", "0", ""}) ==
        encode(instance));
}

struct member_kinds {
  int i_;
  double const d_;
  char c_[1];
  int const* p_;
};

// The member types that the type hashes see.
static_assert(
    std::is_same_v<cista::detail::member_types_t<member_kinds>,
                   cista::detail::type_list<int, double, char[1], int const*>>);

struct current_time_req {
  static constexpr auto const id = 49;
  int version_ = 1;
  ignore s_;
};

TEST_CASE("for_each_field^_1") {
  current_time_req a;
  CHECK(std::vector<std::string>({"49", "1"}) == encode(a));
}
// Whether a member can be changed through a const object depends on the member.
TEST_CASE("for_each_field, const object with a mutable member") {
  struct cached {
    mutable int cache_;
    int value_;
  };
  cached const x{1, 2};
  auto mutable_members = 0;
  cista::for_each_field(x, [&](auto& m) {
    if constexpr (!std::is_const_v<std::remove_reference_t<decltype(m)>>) {
      m = 7;
      ++mutable_members;
    }
  });
  CHECK(mutable_members == 1);
  CHECK(x.cache_ == 7);
  CHECK(x.value_ == 2);
}
