// Which functions serialize a type.
//
// The reflection engine tells Cista's functions from the ones of the user by
// their return type. A function of the user that returns what one of Cista's
// functions returns must still count as a function of the user.
//
// The generic functions read the members of a base class. If that base class
// has functions of its own, they must not be skipped.

#include "doctest.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <utility>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/serialization.h"
#include "cista/verify.h"
#endif

namespace data = cista::offset;

// -- functions with a deduced return type -------------------------------------

namespace forwarding {

// Returns what the generic function returns for the type of a member.
struct handle {
  std::int32_t fd_;
  std::int32_t id_;
};

template <typename Ctx>
auto serialize(Ctx& c, handle const* el, cista::offset_t const pos) {
  c.write(pos, std::int32_t{-1});  // a file descriptor is not written
  return cista::serialize(
      c, &el->id_, pos + static_cast<cista::offset_t>(offsetof(handle, id_)));
}

// Returns what Cista's function for a container returns.
struct counted {
  data::vector<std::int32_t> values_;
  std::int32_t count_;
};

template <typename Ctx>
auto serialize(Ctx& c, counted const* el, cista::offset_t const pos) {
  c.write(pos + static_cast<cista::offset_t>(offsetof(counted, count_)),
          cista::convert_endian<Ctx::MODE>(
              static_cast<std::int32_t>(el->values_.size())));
  return cista::serialize(
      c, &el->values_,
      pos + static_cast<cista::offset_t>(offsetof(counted, values_)));
}

// Return what the generic functions return for the type itself. (The qualified
// calls do not find the functions of this namespace.)
struct range {
  std::int32_t lo_;
  std::int32_t hi_;
};

inline int ser_calls = 0, conv_calls = 0, des_calls = 0, rec_calls = 0;

template <typename Ctx>
auto serialize(Ctx& c, range const* el, cista::offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx>
auto convert_endian_and_ptr(Ctx const& c, range* el) {
  ++conv_calls;
  return cista::convert_endian_and_ptr(c, el);
}

template <typename Ctx>
auto check_state(Ctx const& c, range* el) {
  cista::verify(el->lo_ <= el->hi_, "inverted range");
  return cista::check_state(c, el);
}

template <typename Ctx, typename Fn>
auto recurse(Ctx& c, range* el, Fn&& fn) {
  ++rec_calls;
  return cista::recurse(c, el, std::forward<Fn>(fn));
}

struct tagged {
  std::int32_t a_;
};

template <typename Ctx>
auto deserialize(Ctx const& c, tagged* el) {
  ++des_calls;
  return cista::deserialize(c, el);
}

// Returns what Cista's function for the same container returns.
struct item {
  std::int32_t a_;
};

inline int vector_calls = 0;

template <typename Ctx>
auto serialize(Ctx& c, data::vector<item> const* el,
               cista::offset_t const pos) {
  ++vector_calls;
  return cista::serialize(c, el, pos);
}

struct root {
  handle handle_;
  counted counted_;
  range range_;
  tagged tagged_;
  data::vector<range> ranges_;
  data::vector<tagged> tags_;
  data::vector<item> items_;
};

}  // namespace forwarding

#if CISTA_HAS_REFLECTION
namespace forwarding {
using save_t = cista::serialization_context<cista::buf<cista::byte_buf>,
                                            cista::mode::NONE>;
using load_t = cista::deserialization_context<cista::mode::NONE>;

static_assert(!cista::detail::is_known_serialize_v<save_t, handle>);
static_assert(!cista::detail::is_known_serialize_v<save_t, counted>);
static_assert(!cista::detail::is_known_serialize_v<save_t, range>);
static_assert(!cista::detail::is_known_deserialize_v<load_t, range>);
static_assert(!cista::detail::is_known_deserialize_v<load_t, tagged>);
static_assert(!cista::detail::is_known_serialize_v<save_t, data::vector<item>>);
static_assert(!cista::detail::ser_verbatim_v<save_t, range>);
static_assert(!cista::detail::des_verbatim_v<load_t, range>);
static_assert(!cista::detail::des_verbatim_v<load_t, tagged>);

// Cista's own functions are still known.
static_assert(cista::detail::is_generic_serialize_v<save_t, tagged>);
static_assert(cista::detail::is_generic_deserialize_v<load_t, handle>);
static_assert(
    cista::detail::is_known_serialize_v<save_t, data::vector<tagged>>);
static_assert(
    !cista::detail::is_generic_serialize_v<save_t, data::vector<tagged>>);
}  // namespace forwarding
#endif

TEST_CASE_TEMPLATE(
    "functions with a deduced return type are called", Mode,
    std::integral_constant<cista::mode, cista::mode::NONE>,
    std::integral_constant<cista::mode, cista::mode::DEEP_CHECK>,
    std::integral_constant<cista::mode, cista::mode::SERIALIZE_BIG_ENDIAN>) {
  using namespace forwarding;
  constexpr auto const MODE = Mode::value;

  auto x = root{};
  x.handle_ = {42, 7};
  x.counted_.values_.emplace_back(1);
  x.counted_.values_.emplace_back(2);
  x.counted_.values_.emplace_back(3);
  x.counted_.count_ = -1;  // out of date
  x.range_ = {1, 5};
  x.tagged_.a_ = 9;
  x.ranges_.push_back(range{2, 3});
  x.ranges_.push_back(range{4, 4});
  x.tags_.resize(3U);
  x.items_.push_back(item{11});

  ser_calls = conv_calls = des_calls = rec_calls = vector_calls = 0;
  auto buf = cista::serialize<MODE>(x);
  CHECK(ser_calls == 3);  // the member and the two elements
  CHECK(vector_calls == 1);

  auto const* l = cista::deserialize<root, MODE>(buf);
  CHECK(l->handle_.fd_ == -1);
  CHECK(l->handle_.id_ == 7);
  CHECK(l->counted_.count_ == 3);
  REQUIRE(l->counted_.values_.size() == 3U);
  CHECK(l->counted_.values_[2] == 3);
  CHECK(l->range_.lo_ == 1);
  CHECK(l->range_.hi_ == 5);
  CHECK(l->ranges_[1].hi_ == 4);
  CHECK(l->items_[0].a_ == 11);
  // Once per object and pass. There is a second one with DEEP_CHECK, and after
  // a first pass that has converted something. It does not convert.
  constexpr auto const passes =
      cista::is_mode_enabled(MODE, cista::mode::DEEP_CHECK) ||
              cista::endian_conversion_necessary<MODE>()
          ? 2
          : 1;
  CHECK(conv_calls == 3);
  CHECK(rec_calls == 3 * passes);
  CHECK(des_calls == 4 * passes);
}

TEST_CASE("a check with a deduced return type rejects what it does not like") {
  using namespace forwarding;
  auto x = root{};
  x.range_ = {5, 1};
  auto member = cista::serialize(x);
  CHECK_THROWS(cista::deserialize<root>(member));

  x.range_ = {1, 5};
  x.ranges_.push_back(range{1, 2});
  x.ranges_.push_back(range{9, 2});
  auto element = cista::serialize(x);
  CHECK_THROWS(cista::deserialize<root>(element));

  x.ranges_[1] = range{2, 9};
  auto good = cista::serialize(x);
  CHECK_NOTHROW(cista::deserialize<root>(good));
}

// -- functions that return exactly what Cista's function returns --------------

// decltype(auto) keeps the return type of the qualified call as it is: only the
// overload resolution can tell these functions from Cista's.
namespace exact {

using cista::offset_t;
using save_t = cista::serialization_context<cista::buf<cista::byte_buf>,
                                            cista::mode::NONE>;
using load_t = cista::deserialization_context<cista::mode::NONE>;

inline int ser_calls = 0, load_calls = 0;

// Each type has one function of its own.
struct ser {
  std::int32_t a_;
};
struct ser_non_const {
  std::int32_t a_;
};
struct ser_any_target {
  std::int32_t a_;
};
struct ser_one_context {
  std::int32_t a_;
};
template <typename T>
struct ser_template {
  T a_;
};
enum class ser_enum : std::int32_t { A, B };
struct conv {
  std::int32_t a_;
};
struct check {
  std::int32_t a_;
};
struct des {
  std::int32_t a_;
};
struct rec {
  std::int32_t a_;
};
template <typename T>
struct des_template {
  T a_;
};
struct des_one_context {
  std::int32_t a_;
};
struct element {  // has none: only the containers of it have
  std::int32_t a_;
};

template <typename Ctx>
decltype(auto) serialize(Ctx& c, ser const* el, offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx>
decltype(auto) serialize(Ctx& c, ser_non_const* el, offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Target, cista::mode Mode>
decltype(auto) serialize(cista::serialization_context<Target, Mode>& c,
                         ser_any_target const* el, offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

inline decltype(auto) serialize(save_t& c, ser_one_context const* el,
                                offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx, typename T>
decltype(auto) serialize(Ctx& c, ser_template<T> const* el,
                         offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx>
decltype(auto) serialize(Ctx& c, ser_enum const* el, offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx>
decltype(auto) serialize(Ctx& c, data::vector<element> const* el,
                         offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx>
decltype(auto) convert_endian_and_ptr(Ctx const& c, conv* el) {
  ++load_calls;
  return cista::convert_endian_and_ptr(c, el);
}

template <typename Ctx>
decltype(auto) check_state(Ctx const& c, check* el) {
  ++load_calls;
  return cista::check_state(c, el);
}

template <typename Ctx>
decltype(auto) check_state(Ctx const& c, data::vector<element>* el) {
  ++load_calls;
  return cista::check_state(c, el);
}

template <typename Ctx>
decltype(auto) deserialize(Ctx const& c, des* el) {
  ++load_calls;
  return cista::deserialize(c, el);
}

template <typename Ctx, typename T>
decltype(auto) deserialize(Ctx const& c, des_template<T>* el) {
  ++load_calls;
  return cista::deserialize(c, el);
}

inline decltype(auto) deserialize(load_t const& c, des_one_context* el) {
  ++load_calls;
  return cista::deserialize(c, el);
}

template <typename Ctx, typename Fn>
decltype(auto) recurse(Ctx& c, rec* el, Fn&& fn) {
  ++load_calls;
  return cista::recurse(c, el, std::forward<Fn>(fn));
}

struct saved {
  ser a_;
  ser_any_target b_;
  ser_one_context c_;
  ser_template<std::int32_t> d_;
  ser_enum e_;
  data::vector<ser> f_;
  data::vector<element> g_;
};

struct loaded {
  conv a_;
  check b_;
  des c_;
  rec d_;
  des_template<std::int32_t> e_;
  des_one_context f_;
  data::vector<des> g_;
  data::vector<element> h_;
};

// Overloads for Cista's containers with a template parameter left open.
template <typename T>
struct box {
  T a_;
};
struct key {
  std::int32_t a_;
};

template <typename Ctx, typename V>
decltype(auto) serialize(Ctx& c, data::pair<key, V> const* el,
                         offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx, typename T>
decltype(auto) serialize(Ctx& c, data::vector<box<T>> const* el,
                         offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx, typename... T>
decltype(auto) serialize(Ctx& c, cista::tuple<key, T...> const* el,
                         offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <std::size_t Size>
decltype(auto) serialize(save_t& c, data::array<key, Size> const* el,
                         offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

template <typename Ctx, typename V, typename Fn>
decltype(auto) recurse(Ctx& c, data::pair<key, V>* el, Fn&& fn) {
  ++load_calls;
  return cista::recurse(c, el, std::forward<Fn>(fn));
}

template <typename Ctx, typename Fn, typename... T>
decltype(auto) recurse(Ctx& c, cista::tuple<key, T...>* el, Fn&& fn) {
  ++load_calls;
  return cista::recurse(c, el, std::forward<Fn>(fn));
}

template <typename Ctx, typename T>
decltype(auto) convert_endian_and_ptr(Ctx const& c, data::vector<box<T>>* el) {
  ++load_calls;
  return cista::convert_endian_and_ptr(c, el);
}

template <typename Ctx, typename... T>
decltype(auto) check_state(Ctx const& c, data::variant<key, T...>* el) {
  ++load_calls;
  return cista::check_state(c, el);
}

template <typename Ctx, std::size_t Size>
decltype(auto) deserialize(Ctx const& c, data::array<key, Size>* el) {
  ++load_calls;
  return cista::deserialize(c, el);
}

struct open_containers {
  data::pair<key, std::int32_t> pair_;
  data::vector<box<std::int32_t>> vector_;
  cista::tuple<key, std::int32_t> tuple_;
  data::array<key, 2U> array_;
  data::variant<key, std::int32_t> variant_;
};

#if defined(__cpp_concepts)
struct constrained {
  using is_constrained = void;
  std::int32_t a_;
};

template <typename Ctx, typename T>
  requires requires { typename T::is_constrained; }
decltype(auto) serialize(Ctx& c, T const* el, offset_t const pos) {
  ++ser_calls;
  return cista::serialize(c, el, pos);
}

struct constrained_root {
  constrained a_;
  data::vector<constrained> b_;
};
#endif

#if CISTA_HAS_REFLECTION
template <typename T>
inline constexpr bool user_ser_v =
    !cista::detail::is_known_serialize_v<save_t, T>;
template <typename T>
inline constexpr bool user_des_v =
    !cista::detail::is_known_deserialize_v<load_t, T>;

static_assert(user_ser_v<ser> && user_ser_v<ser_non_const>);
static_assert(user_ser_v<ser_any_target> && user_ser_v<ser_one_context>);
static_assert(user_ser_v<ser_template<int>> && user_ser_v<ser_enum>);
static_assert(user_ser_v<data::vector<element>> && user_ser_v<constrained>);
static_assert(user_des_v<conv> && user_des_v<check> && user_des_v<des>);
static_assert(user_des_v<rec> && user_des_v<des_template<int>>);
static_assert(user_des_v<des_one_context> && user_des_v<data::vector<element>>);

static_assert(user_ser_v<data::pair<key, int>>);
static_assert(user_ser_v<data::vector<box<int>>>);
static_assert(user_ser_v<cista::tuple<key, int>>);
static_assert(user_ser_v<data::array<key, 2U>>);
static_assert(user_des_v<data::pair<key, int>>);
static_assert(user_des_v<data::vector<box<int>>>);
static_assert(user_des_v<cista::tuple<key, int>>);
static_assert(user_des_v<data::array<key, 2U>>);
static_assert(user_des_v<data::variant<key, int>>);

// Not the ones of other instances of the container.
static_assert(!user_ser_v<data::pair<int, key>>);
static_assert(!user_ser_v<data::vector<key>>);
static_assert(!user_ser_v<data::variant<key, int>>);
static_assert(!user_des_v<cista::tuple<int, key>>);
static_assert(!user_des_v<data::variant<int, key>>);

// A function for one direction says nothing about the other, one for a type
// nothing about a type derived from it, one for a container nothing about its
// elements.
struct derived_ser : ser {};
static_assert(!user_des_v<ser> && !user_ser_v<des>);
static_assert(cista::detail::is_generic_serialize_v<save_t, derived_ser>);
static_assert(cista::detail::is_generic_serialize_v<save_t, element>);
static_assert(
    cista::detail::is_container_serialize_v<save_t, data::vector<ser>>);
static_assert(cista::detail::is_container_serialize_v<save_t, data::string>);
#endif

}  // namespace exact

TEST_CASE("functions that return what Cista's function returns: saving") {
  using namespace exact;
  auto x = saved{};
  x.a_.a_ = 1;
  x.d_.a_ = 4;
  x.f_.resize(2U);
  x.f_[1].a_ = 6;
  x.g_.resize(3U);
  x.g_[2].a_ = 7;

  ser_calls = 0;
  auto buf = cista::serialize(x);
  CHECK(ser_calls == 8);  // five members, two elements, one container

  auto const* l = cista::deserialize<saved>(buf);
  CHECK(l->a_.a_ == 1);
  CHECK(l->d_.a_ == 4);
  CHECK(l->f_[1].a_ == 6);
  CHECK(l->g_[2].a_ == 7);

  auto root = ser_non_const{5};
  ser_calls = 0;
  auto root_buf = cista::serialize(root);
  CHECK(ser_calls == 1);
  CHECK(cista::deserialize<ser_non_const>(root_buf)->a_ == 5);
}

TEST_CASE("functions that return what Cista's function returns: loading") {
  using namespace exact;
  auto x = loaded{};
  x.a_.a_ = 1;
  x.g_.resize(2U);
  x.g_[1].a_ = 6;
  x.h_.resize(3U);
  x.h_[2].a_ = 7;
  auto buf = cista::serialize(x);

  load_calls = 0;
  auto const* l = cista::deserialize<loaded>(buf);
  CHECK(load_calls == 9);  // six members, two elements, one container
  CHECK(l->a_.a_ == 1);
  CHECK(l->g_[1].a_ == 6);
  CHECK(l->h_[2].a_ == 7);
}

TEST_CASE("functions that return what Cista's function returns: containers") {
  using namespace exact;
  auto x = open_containers{};
  x.pair_.second = 2;
  x.vector_.resize(2U);
  x.vector_[1].a_ = 3;
  x.array_[1].a_ = 4;
  x.variant_ = std::int32_t{5};

  ser_calls = 0;
  auto buf = cista::serialize(x);
  CHECK(ser_calls == 4);

  load_calls = 0;
  auto const* l = cista::deserialize<open_containers>(buf);
  CHECK(load_calls == 5);
  CHECK(l->pair_.second == 2);
  CHECK(l->vector_[1].a_ == 3);
  CHECK(l->array_[1].a_ == 4);
  REQUIRE(cista::holds_alternative<std::int32_t>(l->variant_));
  CHECK(cista::get<std::int32_t>(l->variant_) == 5);
}

#if defined(__cpp_concepts)
TEST_CASE("functions that return what Cista's function returns: constrained") {
  using namespace exact;
  auto x = constrained_root{};
  x.b_.resize(2U);
  ser_calls = 0;
  auto buf = cista::serialize(x);
  CHECK(ser_calls == 3);
}
#endif

// -- aggregates that take their members from a base class ---------------------

namespace derived {

// One member, and the function of the base class does nothing but visit it:
// these work in every build.
struct id : cista::strong<std::uint32_t, struct id_tag> {};

struct plain_base {
  std::int32_t a_;
};
struct plain : plain_base {};

struct ids {
  id id_;
  plain plain_;
  data::vector<id> more_;
};

}  // namespace derived

TEST_CASE("an aggregate can derive from a type with one member") {
  using namespace derived;
  constexpr auto const MODE =
      cista::mode::SERIALIZE_BIG_ENDIAN | cista::mode::DEEP_CHECK;
  auto x = ids{};
  x.id_.v_ = 0x01020304U;
  x.plain_.a_ = 0x0A0B0C0D;
  x.more_.resize(2U);
  x.more_[1].v_ = 77U;
  auto buf = cista::serialize<MODE>(x);

  // Like the base class itself.
  auto as_base = cista::strong<std::uint32_t, struct id_tag>{0x01020304U};
  auto const base_buf = cista::serialize<MODE>(as_base);
  REQUIRE(buf.size() >= base_buf.size());
  CHECK(std::memcmp(buf.data(), base_buf.data(), base_buf.size()) == 0);

  auto const* l = cista::deserialize<ids, MODE>(buf);
  CHECK(l->id_.v_ == 0x01020304U);
  CHECK(l->plain_.a_ == 0x0A0B0C0D);
  REQUIRE(l->more_.size() == 2U);
  CHECK(l->more_[1].v_ == 77U);
}

#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS

namespace derived {

// Containers whose functions do nothing but visit their members.
struct triple : cista::array<std::int32_t, 3U> {};
struct flags : cista::bitset<70U> {};
struct both : cista::pair<std::int32_t, data::string> {};
struct wide_base {
  std::int32_t a_;
  data::string name_;
};
struct wide : wide_base {};

struct all {
  triple triple_;
  flags flags_;
  both both_;
  wide wide_;
};

}  // namespace derived

TEST_CASE_TEMPLATE(
    "superset: an aggregate can derive from a container that only visits its "
    "members",
    Mode, std::integral_constant<cista::mode, cista::mode::NONE>,
    std::integral_constant<cista::mode, cista::mode::DEEP_CHECK>,
    std::integral_constant<cista::mode, cista::mode::SERIALIZE_BIG_ENDIAN>,
    std::integral_constant<cista::mode, cista::mode::ZERO_PADDING>) {
  using namespace derived;
  constexpr auto const MODE = Mode::value;
  auto x = all{};
  x.triple_[2] = 5;
  x.flags_.set(69U);
  x.both_.first = 3;
  x.both_.second = data::string{"a string that is long enough for the heap",
                                data::string::owning};
  x.wide_.a_ = 9;
  x.wide_.name_ = data::string{"another string that needs the heap, too",
                               data::string::owning};
  auto buf = cista::serialize<MODE>(x);
  auto const* l = cista::deserialize<all, MODE>(buf);
  CHECK(l->triple_[2] == 5);
  CHECK(l->flags_.test(69U));
  CHECK(l->both_.first == 3);
  CHECK(l->both_.second == x.both_.second);
  CHECK(l->wide_.a_ == 9);
  CHECK(l->wide_.name_ == x.wide_.name_);
}

#endif  // CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS

#if CISTA_HAS_REFLECTION

namespace derived {

// An extension type lists its base class like a member: the functions of the
// vector save and load it.
struct[[= cista::attr::reflect]] points : data::vector<std::int32_t> {};

struct[[= cista::attr::reflect]] named_points : data::vector<std::int32_t> {
  data::string name_;
};

struct[[= cista::attr::reflect]] shapes {  // not a standard layout type
  points points_;
  named_points named_;
};

// Not an extension type, but with functions of its own.
struct own : data::vector<std::int32_t> {};

template <typename Ctx>
void serialize(Ctx& c, own const* el, cista::offset_t const pos) {
  cista::serialize(c, static_cast<data::vector<std::int32_t> const*>(el), pos);
}

template <typename Ctx>
void deserialize(Ctx const& c, own* el) {
  cista::deserialize(c, static_cast<data::vector<std::int32_t>*>(el));
}

using save_t = cista::serialization_context<cista::buf<cista::byte_buf>,
                                            cista::mode::NONE>;
using load_t = cista::deserialization_context<cista::mode::NONE>;

// Who takes its members from a base class whose functions would be skipped.
struct not_ok : data::vector<std::int32_t> {};
struct not_ok_either : cista::optional<std::int32_t> {};
struct hooked_base {
  std::int32_t a_, b_;
};
template <typename Ctx>
void serialize(Ctx&, hooked_base const*, cista::offset_t) {}
struct not_ok_user : hooked_base {};

static_assert(
    !cista::detail::ser_bypassed_base_error_v<save_t, not_ok>.empty());
static_assert(
    !cista::detail::des_bypassed_base_error_v<load_t, not_ok>.empty());
static_assert(
    !cista::detail::ser_bypassed_base_error_v<save_t, not_ok_either>.empty());
static_assert(
    !cista::detail::ser_bypassed_base_error_v<save_t, not_ok_user>.empty());
// Only serialize() is overloaded for the base class.
static_assert(
    cista::detail::des_bypassed_base_error_v<load_t, not_ok_user>.empty());
static_assert(!cista::detail::ser_verbatim_v<save_t, not_ok_user>);

static_assert(cista::detail::ser_bypassed_base_error_v<save_t, id>.empty());
static_assert(cista::detail::ser_bypassed_base_error_v<save_t, triple>.empty());
static_assert(cista::detail::ser_bypassed_base_error_v<save_t, flags>.empty());
static_assert(cista::detail::ser_bypassed_base_error_v<save_t, both>.empty());
static_assert(cista::detail::ser_bypassed_base_error_v<save_t, wide>.empty());
static_assert(cista::detail::des_bypassed_base_error_v<load_t, wide>.empty());
static_assert(cista::detail::ser_bypassed_base_error_v<save_t, points>.empty());

}  // namespace derived

TEST_CASE_TEMPLATE(
    "reflection: an extension type that derives from a container", Mode,
    std::integral_constant<cista::mode, cista::mode::NONE>,
    std::integral_constant<cista::mode, cista::mode::DEEP_CHECK>,
    std::integral_constant<cista::mode, cista::mode::SERIALIZE_BIG_ENDIAN>) {
  using namespace derived;
  constexpr auto const MODE = Mode::value;
  auto x = shapes{};
  x.points_.emplace_back(1);
  x.points_.emplace_back(2);
  x.named_.emplace_back(3);
  x.named_.name_ = data::string{"a string that is long enough for the heap",
                                data::string::owning};
  auto buf = cista::serialize<MODE>(x);
  {
    auto const* l = cista::deserialize<shapes, MODE>(buf);
    REQUIRE(l->points_.size() == 2U);
    CHECK(l->points_[1] == 2);
    REQUIRE(l->named_.size() == 1U);
    CHECK(l->named_[0] == 3);
    CHECK(l->named_.name_ == x.named_.name_);
  }

  // The size of the vector is checked: a million elements are not there.
  auto crafted = cista::serialize<MODE>(x);
  auto const size = cista::convert_endian<MODE>(std::uint32_t{1000000U});
  std::memcpy(crafted.data() + sizeof(cista::offset_t), &size, sizeof(size));
  CHECK_THROWS(cista::deserialize<shapes, MODE>(crafted));
}

TEST_CASE(
    "reflection: a type with functions of its own can derive from a "
    "container") {
  auto x = derived::own{};
  x.emplace_back(4);
  x.emplace_back(5);
  auto buf = cista::serialize(x);
  auto const* l = cista::deserialize<derived::own>(buf);
  REQUIRE(l->size() == 2U);
  CHECK((*l)[1] == 5);
}

#endif  // CISTA_HAS_REFLECTION
