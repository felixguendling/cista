#include <sstream>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/string.h"
#include "cista/reflection/for_each_field.h"
#include "cista/reflection/printable.h"
#include "cista/serialization.h"
#endif

TEST_CASE("cista_members to tuple") {
  struct x {};
  struct a : public x {
    auto cista_members() noexcept { return std::tie(a_, b_, c_); }
    int a_{1}, b_{2}, c_{3};
  };
  static_assert(cista::detail::has_cista_members_v<a>);
  auto const obj = a{};
  CHECK(std::get<0>(cista::to_tuple(obj)) == 1);
  CHECK(std::get<1>(cista::to_tuple(obj)) == 2);
  CHECK(std::get<2>(cista::to_tuple(obj)) == 3);
  static_assert(
      std::is_same_v<decltype(std::get<2>(cista::to_tuple(obj))), int const&>);
  static_assert(std::is_same_v<
                std::decay_t<decltype(std::get<2>(cista::to_ptr_tuple(obj)))>,
                int const*>);

  auto obj1 = a{};
  std::get<2>(cista::to_tuple(obj1)) = 77;
  static_assert(
      std::is_same_v<decltype(std::get<2>(cista::to_tuple(obj1))), int&>);
  static_assert(std::is_same_v<
                std::decay_t<decltype(std::get<2>(cista::to_ptr_tuple(obj1)))>,
                int*>);
  CHECK(obj1.c_ == 77);
}

namespace cista_members_printable {

struct x {};
struct a : public x {
  CISTA_PRINTABLE(a, )
  auto cista_members() noexcept { return std::tie(a_, b_, c_); }
  int a_{1}, b_{2}, c_{3};
};
struct b : public x {
  CISTA_PRINTABLE(b, "a", "b", "c")
  auto cista_members() noexcept { return std::tie(a_, b_, c_); }
  int a_{1}, b_{2}, c_{3};
};

TEST_CASE("cista_members printable") {
  std::stringstream ss;
  ss << a{};
  CHECK(ss.str() == "{1, 2, 3}");
}

TEST_CASE("cista_members printable names") {
  std::stringstream ss;
  ss << b{};
  CHECK(ss.str() == "{a=1, b=2, c=3}");
}

struct parent {
  parent() = default;
  explicit parent(double u) : u_{u} {}
  auto cista_members() noexcept { return std::tie(u_, v_, w_); }
  double u_{1}, v_{2}, w_{3};
};
struct serialize_me : public parent {
  static int s_;
  auto cista_members() noexcept { return std::tie(u_, v_, w_, a_, j_); }
  int a_{0};
  struct inner : public parent {
    auto cista_members() noexcept { return std::tie(u_, v_, w_, b_, c_, d_); }
    int b_{0};
    int c_{0};
    cista::raw::string d_;
  } j_;
};

#ifndef CISTA_TEST_NO_RAW_SERIALIZATION
TEST_CASE("cista_members serialization") {
  cista::byte_buf buf;

  {
    serialize_me obj;
    obj.a_ = 1;
    obj.j_.b_ = 2;
    obj.j_.c_ = 3;
    obj.j_.d_ = cista::raw::string{"testtes"};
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
#endif

}  // namespace cista_members_printable

namespace cista_members_c_array {

namespace data = cista::offset;

struct c_arrays {
  auto cista_members() { return std::tie(numbers_, names_, x_); }
  int numbers_[3]{};
  data::string names_[2]{};
  int x_{0};
};

template <std::size_t Size>
struct one_c_array {
  auto cista_members() { return std::tie(el_); }
  int el_[Size]{};
};

// Saves and loads a struct with C arrays. The strings are too long to be stored
// inside the string object: their pointers have to be found inside the array.
// Returns the saved bytes.
template <cista::mode Mode>
cista::byte_buf check_save_and_load() {
  auto in = c_arrays{};
  in.numbers_[0] = 1;
  in.numbers_[2] = 3;
  in.names_[0] = data::string{"first string on the heap"};
  in.names_[1] = data::string{"second string on the heap"};
  in.x_ = 4;
  auto const saved = cista::serialize<Mode>(in);

  auto buf = saved;
  auto const& out = *cista::deserialize<c_arrays, Mode>(buf);
  CHECK(out.numbers_[0] == 1);
  CHECK(out.numbers_[1] == 0);
  CHECK(out.numbers_[2] == 3);
  CHECK(out.names_[0] == "first string on the heap");
  CHECK(out.names_[1] == "second string on the heap");
  CHECK(out.x_ == 4);
  return saved;
}

TEST_CASE("cista_members with C arrays") {
  constexpr auto const kMode =
      cista::mode::WITH_STATIC_VERSION | cista::mode::DEEP_CHECK;
  check_save_and_load<kMode>();

  // Big endian: numbers_[2] = 3 is saved as 0, 0, 0, 3 on every machine.
  constexpr auto const kBigEndian = kMode | cista::mode::SERIALIZE_BIG_ENDIAN;
  auto const saved = check_save_and_load<kBigEndian>();
  auto const pos =
      static_cast<std::size_t>(cista::data_start(kBigEndian) +
                               cista_member_offset(c_arrays, numbers_)) +
      2U * sizeof(int);
  CHECK(saved[pos] == 0U);
  CHECK(saved[pos + 3U] == 3U);

  // The array size is part of the type hash. Otherwise, the version check would
  // accept a file that was written with a different array size.
  CHECK(cista::static_type_hash<one_c_array<3>>() !=
        cista::static_type_hash<one_c_array<4>>());
  CHECK(cista::type_hash<one_c_array<3>>() !=
        cista::type_hash<one_c_array<4>>());
}

}  // namespace cista_members_c_array
