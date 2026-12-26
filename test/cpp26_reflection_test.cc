// Behaviour of the C++26 backends:
// superset types, the reflection API, customisation detection, pointer
// reachability, skipped members, deterministic output, extension types.

#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/equal_to.h"
#include "cista/hashing.h"
#include "cista/reflection/comparable.h"
#include "cista/reflection/member_index.h"
#include "cista/reflection/printable.h"
#include "cista/serialization.h"
#endif

namespace data = cista::offset;

namespace {

template <typename T>
[[maybe_unused]] std::vector<std::uint8_t> bytes_of(T const& v) {
  auto const* p = reinterpret_cast<std::uint8_t const*>(&v);
  return {p, p + sizeof(T)};
}

}  // namespace

TEST_CASE("backend selection") {
#if CISTA_HAS_REFLECTION
  CHECK(cista::active_reflection_backend ==
        cista::reflection_backend::reflection);
  CHECK(CISTA_BACKEND == CISTA_BACKEND_REFLECTION);
#elif CISTA_HAS_BINDING_PACKS
  CHECK(cista::active_reflection_backend == cista::reflection_backend::packs);
  CHECK(CISTA_BACKEND == CISTA_BACKEND_PACKS);
#else
  CHECK(cista::active_reflection_backend == cista::reflection_backend::legacy);
  CHECK(CISTA_BACKEND == CISTA_BACKEND_LEGACY);
#endif
}

// Floating point durations are converted, unlike plain floating point members:
// the engine once took them for verbatim and wrote them unconverted.
TEST_CASE("big endian: durations and time points of every representation") {
  using seconds_t = std::chrono::duration<double>;
  using instant = std::chrono::time_point<std::chrono::system_clock, seconds_t>;
  struct times {
    seconds_t d;
    instant t;
    std::chrono::duration<std::int32_t> i;
    std::int32_t x;
  };
  constexpr auto const MODE =
      cista::mode::SERIALIZE_BIG_ENDIAN | cista::mode::DEEP_CHECK;

  auto v = times{seconds_t{1.5}, instant{seconds_t{-2.0}},
                 std::chrono::duration<std::int32_t>{3}, 4};
  auto buf = cista::serialize<MODE>(v);
  auto const expected =
      std::vector<std::uint8_t>{0x3F, 0xF8, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0,
                                0,    0,    0, 0, 0, 0, 0, 3, 0,    0, 0, 4};
  CHECK(buf == expected);

  auto const* l = cista::deserialize<times, MODE>(buf);
  CHECK(l->d == v.d);
  CHECK(l->t == v.t);
  CHECK(l->i == v.i);
  CHECK(l->x == v.x);
}

TEST_CASE("type hashes of cstring and std::pair") {
  struct names {
    data::cstring s;
    int x;
  };
  CHECK(cista::type_hash<names>() != cista::type_hash<int>());
  CHECK(cista::static_type_hash<names>() != cista::static_type_hash<int>());
  CHECK(cista::type_hash<std::pair<int, char>>() ==
        cista::type_hash<cista::pair<int, char>>());

  constexpr auto const MODE =
      cista::mode::WITH_VERSION | cista::mode::DEEP_CHECK;
  auto n =
      names{data::cstring{"a string that does not fit into the object"}, 7};
  auto const buf = cista::serialize<MODE>(n);
  CHECK(cista::deserialize<names, MODE>(buf)->s == n.s);
}

// ---- to_tuple keeps the structured binding meaning ------------------------

TEST_CASE("to_tuple of a top-level C array and of std::array") {
  int a[3] = {1, 2, 3};
  auto t = cista::to_tuple(a);
  static_assert(std::tuple_size_v<decltype(t)> == 3U);
  CHECK(std::get<2>(t) == 3);

  auto s = std::array<int, 3>{4, 5, 6};
  auto u = cista::to_tuple(s);
  static_assert(std::tuple_size_v<decltype(u)> == 3U);
  CHECK(std::get<0>(u) == 4);
}

// ---- GCC 16.2 bug regression: same-shaped local classes ---------------------

namespace {
int sum_fields_1() {
  struct S {
    int a_;
    int b_;
  };
  S s{1, 2};
  auto r = 0;
  cista::for_each_field(s, [&](auto const& f) { r += f; });
  return r;
}
int sum_fields_2() {
  struct S {
    int a_;
    int b_;
  };
  S s{3, 4};
  auto r = 0;
  cista::for_each_field(s, [&](auto const& f) { r += f; });
  return r;
}
}  // namespace

TEST_CASE("same-shaped function-local classes") {
  CHECK(sum_fields_1() == 3);
  CHECK(sum_fields_2() == 7);
}

// ---- superset types: accepted by the C++26 backends only -------------------

#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS

namespace superset {

struct empty_base {};
struct with_empty_base : empty_base {
  std::int32_t a;
  std::int32_t b;
};

struct data_base {
  std::int32_t x;
  data::string s;
};
struct all_in_base : data_base {};

struct c_array {
  data::string strs[2];
  std::int32_t ints[3];
  data::vector<std::int32_t> vecs[2];
};

#define CISTA_M10(p) \
  std::int32_t p##0, p##1, p##2, p##3, p##4, p##5, p##6, p##7, p##8, p##9
struct wide200 {
  CISTA_M10(a);
  CISTA_M10(b);
  CISTA_M10(c);
  CISTA_M10(d);
  CISTA_M10(e);
  CISTA_M10(f);
  CISTA_M10(g);
  CISTA_M10(h);
  CISTA_M10(i);
  CISTA_M10(j);
  CISTA_M10(k);
  CISTA_M10(l);
  CISTA_M10(m);
  CISTA_M10(n);
  CISTA_M10(o);
  CISTA_M10(p);
  CISTA_M10(q);
  CISTA_M10(r);
  CISTA_M10(s);
  CISTA_M10(t);
  data::string last;
};
#undef CISTA_M10

}  // namespace superset

TEST_CASE("superset: more than 128 members") {
  auto w = superset::wide200{};
  w.a0 = 7;
  w.t9 = 9;
  w.last = "the last member of two hundred and one";
  static_assert(std::tuple_size_v<decltype(cista::to_tuple(w))> == 201U);
  auto const buf = cista::serialize<cista::mode::WITH_VERSION>(w);
  auto const* l =
      cista::deserialize<superset::wide200, cista::mode::WITH_VERSION>(buf);
  CHECK(l->a0 == 7);
  CHECK(l->t9 == 9);
  CHECK(l->last == w.last);
}

TEST_CASE("superset: empty base") {
  auto v = superset::with_empty_base{};
  v.a = 1;
  v.b = 2;
  static_assert(std::tuple_size_v<decltype(cista::to_tuple(v))> == 2U);
  auto const buf = cista::serialize<cista::mode::WITH_VERSION>(v);
  auto const* l =
      cista::deserialize<superset::with_empty_base, cista::mode::WITH_VERSION>(
          buf);
  CHECK(l->a == 1);
  CHECK(l->b == 2);
}

TEST_CASE("superset: all data in one base") {
  // The members of the base must be visited: otherwise the string would be
  // written without its characters.
  auto v = superset::all_in_base{};
  v.x = 5;
  v.s = "a string that is longer than the short buffer";
  static_assert(std::tuple_size_v<decltype(cista::to_tuple(v))> == 2U);
  auto const buf = cista::serialize<cista::mode::WITH_VERSION>(v);
  CHECK(buf.size() == 8U + sizeof(v) + v.s.size());
  auto const* l =
      cista::deserialize<superset::all_in_base, cista::mode::WITH_VERSION>(buf);
  CHECK(l->x == 5);
  CHECK(l->s == v.s);
}

TEST_CASE("superset: C-array members") {
  auto v = superset::c_array{};
  v.strs[0] = "zero";
  v.strs[1] = "one is long enough for the heap, really";
  v.ints[0] = 1;
  v.ints[2] = 3;
  v.vecs[1].push_back(42);
  auto const buf =
      cista::serialize<cista::mode::WITH_VERSION | cista::mode::WITH_INTEGRITY>(
          v);
  auto const* l =
      cista::deserialize<superset::c_array, cista::mode::WITH_VERSION |
                                                cista::mode::WITH_INTEGRITY |
                                                cista::mode::DEEP_CHECK>(buf);
  CHECK(l->strs[0] == v.strs[0]);
  CHECK(l->strs[1] == v.strs[1]);
  CHECK(l->ints[2] == 3);
  REQUIRE(l->vecs[1].size() == 1U);
  CHECK(l->vecs[1][0] == 42);

  auto const be = cista::serialize<cista::mode::SERIALIZE_BIG_ENDIAN>(v);
  auto be_copy = be;
  auto const* lb =
      cista::deserialize<superset::c_array, cista::mode::SERIALIZE_BIG_ENDIAN>(
          be_copy);
  CHECK(lb->ints[2] == 3);
  CHECK(lb->vecs[1][0] == 42);
}

// Superset types get a type hash that is new wire format. These values are
// frozen at the first release that accepts them: every C++26
// backend must produce them.
TEST_CASE("superset: pinned type hashes") {
#if defined(CISTA_FNV1A) || (!defined(CISTA_XXH3) && !defined(CISTA_WYHASH) && \
                             !defined(CISTA_WYHASH_FASTEST))
  CHECK(cista::type_hash<superset::with_empty_base>() == 0x1604e7d0e9b89bbaULL);
  CHECK(cista::type_hash<superset::all_in_base>() == 0x9039f4a4abb143e5ULL);
  CHECK(cista::type_hash<superset::c_array>() == 0x6d82c4b9233d8443ULL);
  CHECK(cista::type_hash<superset::wide200>() == 0x045c3fb773a4464cULL);
  CHECK(cista::static_type_hash<superset::with_empty_base>() ==
        0x1604e7d0e9b89bbaULL);
  CHECK(cista::static_type_hash<superset::all_in_base>() ==
        0x9039f4a4abb143e5ULL);
  CHECK(cista::static_type_hash<superset::c_array>() == 0x29b2a870b187b347ULL);
#endif
}

#endif  // CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS

// ---- deterministic output: mode::ZERO_PADDING, all backends ----------------

namespace padding {
struct padded {
  std::uint8_t a;
  std::uint64_t b;
  std::uint16_t c;
};
struct holder {
  std::uint32_t n;
  data::vector<padded> v;
  padded p;
  data::hash_map<std::int32_t, std::int64_t> m;
  cista::optional<std::int64_t> empty_opt;
  data::variant<std::uint8_t, std::int64_t> var;
};
}  // namespace padding

TEST_CASE("ZERO_PADDING writes zeros into bytes that carry no data") {
  alignas(padding::holder) unsigned char mem[sizeof(padding::holder)];
  std::memset(mem, 0xAB, sizeof(mem));
  auto& h = *new (mem) padding::holder{};
  std::memset(static_cast<void*>(&h.p), 0xCD, sizeof(h.p));
  h.n = 3U;
  for (auto i = 0U; i != 3U; ++i) {
    auto x = padding::padded{};
    std::memset(static_cast<void*>(&x), 0xEF, sizeof(x));
    x.a = static_cast<std::uint8_t>(i);
    x.b = i * 10U;
    x.c = static_cast<std::uint16_t>(i + 1U);
    h.v.push_back(x);
  }
  h.p.a = 1U;
  h.p.b = 2U;
  h.p.c = 3U;
  h.m.emplace(1, 2);
  h.var = std::uint8_t{7U};

  constexpr auto const MODE = cista::mode::ZERO_PADDING;
  auto const buf = cista::serialize<MODE>(h);

  // The root object's padding.
  auto const root_padding =
      std::vector<std::size_t>{4U, 5U, 6U, 7U};  // after n
  for (auto const i : root_padding) {
    CHECK(buf[i] == 0U);
  }
  // The padding inside the nested struct and inside the vector elements.
  auto const check_padded = [&](std::size_t const at) {
    for (auto i = 1U; i != 8U; ++i) {
      CHECK(buf[at + i] == 0U);
    }
    for (auto i = 18U; i != 24U; ++i) {
      CHECK(buf[at + i] == 0U);
    }
  };
  check_padded(offsetof(padding::holder, p));
  auto const* l = cista::deserialize<padding::holder>(buf);
  REQUIRE(l->v.size() == 3U);
  auto const vec_start = static_cast<std::size_t>(
      reinterpret_cast<std::uint8_t const*>(l->v.data()) - buf.data());
  for (auto i = 0U; i != 3U; ++i) {
    check_padded(vec_start + i * sizeof(padding::padded));
    CHECK(l->v[i].b == i * 10U);
  }
  CHECK(l->p.c == 3U);
  CHECK(l->m.at(1) == 2);
  CHECK(cista::get<std::uint8_t>(l->var) == 7U);

  // Same value, other garbage: the bytes must be the same.
  alignas(padding::holder) unsigned char mem2[sizeof(padding::holder)];
  std::memset(mem2, 0x11, sizeof(mem2));
  auto& h2 = *new (mem2) padding::holder{};
  h2.n = 3U;
  for (auto i = 0U; i != 3U; ++i) {
    auto x = padding::padded{};
    std::memset(static_cast<void*>(&x), 0x22, sizeof(x));
    x.a = static_cast<std::uint8_t>(i);
    x.b = i * 10U;
    x.c = static_cast<std::uint16_t>(i + 1U);
    h2.v.push_back(x);
  }
  std::memset(static_cast<void*>(&h2.p), 0x33, sizeof(h2.p));
  h2.p.a = 1U;
  h2.p.b = 2U;
  h2.p.c = 3U;
  h2.m.emplace(1, 2);
  h2.var = std::uint8_t{7U};
  CHECK(cista::serialize<MODE>(h2) == buf);

  h.~holder();
  h2.~holder();
}

// Bytes that carry no data are set after construction, so that the compiler
// cannot drop the writes.
namespace {
template <typename T>
void fill_bytes(T& x, std::size_t const from, std::size_t const to,
                std::uint8_t const value) {
  auto* const p = reinterpret_cast<std::uint8_t*>(&x);
  for (auto i = from; i != to; ++i) {
    *const_cast<std::uint8_t volatile*>(p + i) = value;
  }
}
}  // namespace

TEST_CASE("ZERO_PADDING: tuple and hash_map header") {
  constexpr auto const MODE = cista::mode::ZERO_PADDING;

  using tuple_t = cista::tuple<std::uint8_t, std::uint64_t>;
  auto t = tuple_t{std::uint8_t{1U}, std::uint64_t{2U}};
  auto const first = reinterpret_cast<std::uint8_t const*>(&cista::get<0>(t)) -
                     reinterpret_cast<std::uint8_t const*>(&t);
  auto const pad = first == 0 ? 1U : 9U;  // the element order is not fixed
  fill_bytes(t, pad, pad + 7U, 0xABU);
  auto const tb = cista::serialize<MODE>(t);
  for (auto i = pad; i != pad + 7U; ++i) {
    CHECK(tb[i] == 0U);
  }
  auto const* tl = cista::deserialize<tuple_t>(tb);
  CHECK(cista::get<0>(*tl) == 1U);
  CHECK(cista::get<1>(*tl) == 2U);

  using map_t = data::hash_map<std::int32_t, std::int32_t>;
  auto a = map_t{};
  auto b = map_t{};
  a.emplace(1, 2);
  b.emplace(1, 2);
  auto const end = static_cast<std::size_t>(
      reinterpret_cast<std::uint8_t const*>(&a.self_allocated_) + 1 -
      reinterpret_cast<std::uint8_t const*>(&a));
  fill_bytes(a, end, sizeof(map_t), 0xABU);
  fill_bytes(b, end, sizeof(map_t), 0x55U);
  auto const mb = cista::serialize<MODE>(a);
  CHECK(mb == cista::serialize<MODE>(b));
  CHECK(cista::deserialize<map_t>(mb)->at(1) == 2);
}

// The member initialisers make this a class whose tail padding a derived
// class may use, although it is an aggregate.
namespace tail {
struct parent {
  std::int32_t x_{0};
  std::int8_t y_{0};
};
struct child : parent {
  child() = default;
  auto cista_members() {
    return std::tie(*static_cast<parent*>(this), z_, name_);
  }
  std::int8_t z_{0};
  data::string name_;
};
struct child_first : parent {
  child_first() = default;
  // The base comes last: its padding must not be zeroed over z_ either.
  auto cista_members() { return std::tie(z_, *static_cast<parent*>(this)); }
  std::int8_t z_{0};
};
}  // namespace tail

TEST_CASE("ZERO_PADDING keeps members in the tail padding of a base") {
  constexpr auto const MODE = cista::mode::ZERO_PADDING;
  auto c = tail::child{};
  c.x_ = 1;
  c.y_ = 2;
  c.z_ = 3;
  c.name_ = "a name that does not fit into the short buffer";
  auto const buf = cista::serialize<MODE>(c);
  auto const* l = cista::deserialize<tail::child>(buf);
  CHECK(l->x_ == 1);
  CHECK(l->y_ == 2);
  CHECK(l->z_ == 3);
  CHECK(l->name_ == c.name_);

  auto f = tail::child_first{};
  f.x_ = 4;
  f.y_ = 5;
  f.z_ = 6;
  auto const fbuf = cista::serialize<MODE>(f);
  auto const* fl = cista::deserialize<tail::child_first>(fbuf);
  CHECK(fl->x_ == 4);
  CHECK(fl->y_ == 5);
  CHECK(fl->z_ == 6);
}

// C arrays inside containers were accepted before the C++26 backends: their
// hashes must stay what the C++17 release computes (values from master).
TEST_CASE("type hash of C arrays in containers is unchanged") {
#if defined(CISTA_FNV1A) || (!defined(CISTA_XXH3) && !defined(CISTA_WYHASH) && \
                             !defined(CISTA_WYHASH_FASTEST))
  if constexpr (sizeof(cista::offset_t) == 8U) {
    using a3 = int[3];
    CHECK(cista::type_hash<cista::pair<a3, int>>() == 0xcdbe192926c8ae03ULL);
    CHECK(cista::type_hash<data::ptr<a3>>() == 0x5c284d451579a8e7ULL);
    CHECK(cista::type_hash<cista::optional<a3>>() == 0xb722e00189a7d19aULL);
#if CISTA_HAS_CT_TYPE_HASH
    CHECK(cista::type_hash_v<cista::pair<a3, int>> == 0xcdbe192926c8ae03ULL);
    CHECK(cista::type_hash_v<data::ptr<a3>> == 0x5c284d451579a8e7ULL);
    CHECK(cista::type_hash_v<cista::optional<a3>> == 0xb722e00189a7d19aULL);
    CHECK(cista::type_hash_v<cista::array<a3, 2>> ==
          cista::type_hash<cista::array<a3, 2>>());
#endif
  }
#endif
}

TEST_CASE("wide strings and integer vectors in big endian") {
  // More elements than one block of write_converted, and a rest.
  struct root {
    data::vector<std::uint32_t> ints;
    data::vector<std::uint16_t> shorts;
    data::u16string text;
    data::u32string small;
  };
  auto r = root{};
  for (auto i = 0U; i != 131U; ++i) {
    r.ints.push_back(i * 0x01020304U);
    r.shorts.push_back(static_cast<std::uint16_t>(i * 0x0102U));
  }
  r.text =
      u"a wide string that is certainly longer than one block of the "
      u"converter, which holds sixty-four characters";
  r.small = U"ab";
  constexpr auto const BE = cista::mode::SERIALIZE_BIG_ENDIAN;
  auto buf = cista::serialize<BE>(r);
  auto const* l = cista::deserialize<root, BE>(buf);
  CHECK(l->ints == r.ints);
  CHECK(l->shorts == r.shorts);
  CHECK(l->text == r.text);
  CHECK(l->small == r.small);
  auto const plain = cista::serialize(r);
  auto const* p = cista::deserialize<root>(plain);
  CHECK(p->text == r.text);
  CHECK(p->small == r.small);
}

// User code may call Cista's hooks for an object that nobody has checked.
TEST_CASE("hooks that are called directly check the pointer they convert") {
  auto const v = data::vector<std::uint32_t>{1U, 2U, 3U};
  auto buf = cista::serialize(v);
  using ctx_t = cista::deserialization_context<cista::mode::NONE>;
  auto const c = ctx_t{buf.data(), buf.data() + buf.size()};
  auto* const inside =
      reinterpret_cast<data::vector<std::uint32_t>*>(buf.data());
  CHECK_NOTHROW(convert_endian_and_ptr(c, inside));

  auto outside_vec = data::vector<std::uint32_t>{};
  auto outside_unique = data::unique_ptr<std::uint32_t>{};
  auto outside_string =
      data::string{"a string that does not fit into the short buffer"};
  CHECK_THROWS(convert_endian_and_ptr(c, &outside_vec));
  CHECK_THROWS(convert_endian_and_ptr(c, &outside_unique));
  CHECK_THROWS(convert_endian_and_ptr(c, &outside_string));
}

#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS

namespace array_key {
struct ids {
  std::int32_t id[3];
};
struct name {
  char text[4];  // not zero-terminated when full
};
struct nested {
  std::int32_t m[2][2];
};
}  // namespace array_key

TEST_CASE("superset: C-array members are hashed by value") {
  auto const same = [](auto const& a, auto const& b) {
    using T = cista::decay_t<decltype(a)>;
    return cista::equal_to<T>{}(a, b) &&
           cista::hashing<T>{}(a) == cista::hashing<T>{}(b);
  };
  CHECK(same(array_key::ids{{1, 2, 3}}, array_key::ids{{1, 2, 3}}));
  CHECK(!same(array_key::ids{{1, 2, 3}}, array_key::ids{{1, 2, 4}}));
  CHECK(same(array_key::name{{'a', 'b', 'c', 'd'}},
             array_key::name{{'a', 'b', 'c', 'd'}}));
  CHECK(same(array_key::nested{{{1, 2}, {3, 4}}},
             array_key::nested{{{1, 2}, {3, 4}}}));
  CHECK(
      cista::hashing<array_key::nested>{}(
          array_key::nested{{{1, 2}, {3, 4}}}) !=
      cista::hashing<array_key::nested>{}(array_key::nested{{{1, 2}, {3, 5}}}));

  auto m = data::hash_map<array_key::ids, std::int32_t>{};
  m[array_key::ids{{1, 2, 3}}] = 7;
  auto const buf = cista::serialize(m);
  auto const* l = cista::deserialize<decltype(m)>(buf);
  auto const it = l->find(array_key::ids{{1, 2, 3}});
  REQUIRE(it != l->end());
  CHECK(it->second == 7);
}

#endif  // CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS

namespace refs {
struct view {
  CISTA_COMPARABLE()
  std::string const& name;
  std::int32_t id;
};
}  // namespace refs

TEST_CASE("types with reference members can be compared and visited") {
  auto const s = std::string{"n"};
  auto const a = refs::view{s, 1};
  auto const b = refs::view{s, 2};
  CHECK(a == a);
  CHECK(a != b);
  CHECK(a < b);
  auto n = 0;
  cista::for_each_field(a, [&](auto&&) { ++n; });
  CHECK(n == 2);
}

// ---- reflection engine only
// ---------------------------------------------------

#if CISTA_HAS_REFLECTION

namespace names {
struct point {
  std::int32_t x;
  std::int32_t y;
  data::string label;
};
template <typename T>
struct wrap {
  struct inner {
    T v;
  };
};
}  // namespace names

TEST_CASE("reflection: field names, qualified names, member_index") {
  constexpr auto const& n = cista::field_names<names::point>();
  static_assert(n.size() == 3U);
  CHECK(n[0] == "x");
  CHECK(n[2] == "label");
  CHECK(cista::qualified_name<names::point>() == "names::point");
  CHECK(cista::qualified_name<names::wrap<int>::inner>() ==
        "names::wrap<int>::inner");
  static_assert(cista::member_index<&names::point::y>() == 1U);
  static_assert(cista::member_index<&names::point::label>() == 2U);

  auto p = names::point{1, 2, "hi"};
  auto seen = std::string{};
  cista::for_each_field_named(p, [&](std::string_view name, auto const&) {
    seen += name;
    seen += ';';
  });
  CHECK(seen == "x;y;label;");

  std::stringstream ss;
  cista::print(ss, p);
  CHECK(ss.str() == "{x=1, y=2, label=hi}");
}

// -- customisation detection: one test per entry point ---------------------

namespace custom {

struct ints_ser {
  std::int32_t a, b;
};
struct ints_des {
  std::int32_t a, b;
};
struct ints_conv {
  std::int32_t a, b;
};
struct ints_check {
  std::int32_t a, b;
};
struct ints_rec {
  std::int32_t a, b;
};

inline int ser_calls = 0, des_calls = 0, conv_calls = 0, check_calls = 0,
           rec_calls = 0;

template <typename Ctx>
void serialize(Ctx&, ints_ser const*, cista::offset_t) {
  ++ser_calls;
}
template <typename Ctx>
void deserialize(Ctx const&, ints_des*) {
  ++des_calls;
}
template <typename Ctx>
void convert_endian_and_ptr(Ctx const&, ints_conv*) {
  ++conv_calls;
}
template <typename Ctx>
void check_state(Ctx const&, ints_check*) {
  ++check_calls;
}
template <typename Ctx, typename Fn>
void recurse(Ctx&, ints_rec*, Fn&&) {
  ++rec_calls;
}

struct parent {
  std::int32_t x;
  ints_ser s;
  ints_des d;
  ints_conv c;
  ints_check k;
  ints_rec r;
  data::vector<ints_ser> vs;
  data::vector<ints_des> vd;
};

}  // namespace custom

TEST_CASE("reflection: user overloads are still called") {
  using cista::detail::is_generic_serialize_v;
  auto p = custom::parent{};
  p.vs.resize(2U);
  p.vd.resize(3U);
  auto buf = cista::serialize(p);
  CHECK(custom::ser_calls == 3);  // the member and the two elements

  cista::deserialize<custom::parent>(buf);
  CHECK(custom::des_calls == 4);  // the member and the three elements
  CHECK(custom::conv_calls == 1);
  CHECK(custom::check_calls == 1);
  CHECK(custom::rec_calls == 1);
}

// -- pointer reachability --------------------------------------------------

namespace reach {
struct no_ptr {
  std::int32_t a;
  data::vector<std::int32_t> v;
  data::unique_ptr<std::int64_t> u;
  data::hash_map<data::string, data::vector<std::int32_t>> m;
};
struct tree {
  std::int32_t v;
  data::vector<data::unique_ptr<tree>> children;
};
struct with_ptr {
  data::ptr<std::int32_t> p;
};
struct ptr_base {
  data::ptr<std::int32_t> p;
};
struct ptr_in_base : ptr_base {};
struct opaque {
  std::int32_t x;
};
template <typename Ctx>
void serialize(Ctx&, opaque const*, cista::offset_t) {}
struct behind_overload {
  opaque o;
};
}  // namespace reach

namespace {
template <typename T>
using reach_ctx = cista::serialization_context<cista::buf<>, cista::mode::NONE>;

template <typename T>
inline constexpr bool reaches_v =
    cista::detail::may_reach_raw_ptr_v<reach_ctx<T>, T>;

template <typename T>
std::vector<std::uint8_t> serialize_tracked(T& v) {
  auto b = cista::buf{};
  auto c =
      cista::serialization_context<cista::buf<>, cista::mode::NONE, true>{b};
  cista::serialize(c, &v, c.write(&v, sizeof(T), alignof(T)));
  return std::move(b.buf_);
}
}  // namespace

TEST_CASE("reflection: pointer reachability") {
#if !defined(CISTA_NO_PTR_ELISION)
  static_assert(!reaches_v<reach::no_ptr>);
  static_assert(!reaches_v<reach::tree>);  // cyclic type graph
#endif
  static_assert(reaches_v<reach::with_ptr>);
  static_assert(reaches_v<reach::ptr_in_base>);  // pointer in a base
  static_assert(reaches_v<reach::behind_overload>);  // unknown: track

  auto t = reach::tree{};
  t.v = 1;
  t.children.emplace_back(data::make_unique<reach::tree>());
  t.children[0]->v = 2;
  CHECK(cista::serialize(t) == serialize_tracked(t));

  auto n = reach::no_ptr{};
  n.v.push_back(3);
  n.u = data::make_unique<std::int64_t>(4);
  n.m["k"].push_back(5);
  CHECK(cista::serialize(n) == serialize_tracked(n));
}

// -- compile-time type hash ------------------------------------------------

namespace ct_hash {
struct[[= cista::attr::reflect]] no_default {
  explicit no_default(std::int32_t x) : x_{x} {}
  std::int32_t x_;
  data::vector<data::string> v_;
};
struct plain {
  std::int32_t a;
  data::string b;
};
}  // namespace ct_hash

#if CISTA_HAS_CT_TYPE_HASH
static_assert(cista::type_hash_v<std::int32_t> ==
              cista::detail::ct_type_hash_result_v<std::int32_t>.h_);
TEST_CASE("reflection: compile-time type hash") {
  CHECK(cista::type_hash_v<ct_hash::plain> ==
        cista::type_hash<ct_hash::plain>());
  // Not default-constructible.
  constexpr auto const h = cista::type_hash_v<ct_hash::no_default>;
  CHECK(h == cista::detail::run_time_type_hash(
                 cista::detail::steps_of<ct_hash::no_default>()));
}
#endif

// -- skipped members -------------------------------------------------------

namespace skip {
struct[[= cista::attr::reflect]] cache_line {
  std::int32_t value;
  [[= cista::attr::skip]] std::int64_t cached;
  data::string name;
};
struct[[= cista::attr::reflect]] same_without_skip {
  std::int32_t value;
  data::string name;
};
}  // namespace skip

TEST_CASE("reflection: skip writes zeros") {
  auto v = skip::cache_line{};
  v.value = 9;
  v.cached = 0x1122334455667788;
  v.name = "a name that needs the heap, a long one";
  auto const buf = cista::serialize(v);
  auto const at = offsetof(skip::cache_line, cached);
  for (auto i = 0U; i != sizeof(v.cached); ++i) {
    CHECK(buf[at + i] == 0U);
  }
  auto const* l = cista::deserialize<skip::cache_line>(buf);
  CHECK(l->value == 9);
  CHECK(l->cached == 0);
  CHECK(l->name == v.name);
  static_assert(std::tuple_size_v<decltype(cista::to_tuple(v))> == 2U);
}

// -- extension types -------------------------------------------------------

namespace ext {
struct base {
  std::int32_t x;
  std::int32_t y;
};
struct[[= cista::attr::reflect]] derived : base {
  derived() = default;
  derived(std::int32_t x, std::int32_t y, std::int64_t z, char const* s)
      : base{x, y}, z_{z}, secret_{s} {}
  std::int64_t z() const { return z_; }
  data::string const& secret() const { return secret_; }

private:
  std::int64_t z_{0};
  data::string secret_;
};
}  // namespace ext

TEST_CASE("reflection: extension type with a base and private members") {
  auto v = ext::derived{1, 2, 3, "private data that lives on the heap"};
  constexpr auto const& n = cista::field_names<ext::derived>();
  static_assert(n.size() == 3U);
  CHECK(n[0] == "base");
  CHECK(n[1] == "z_");
  auto const buf = cista::serialize<cista::mode::WITH_VERSION>(v);
  auto const* l =
      cista::deserialize<ext::derived, cista::mode::WITH_VERSION |
                                           cista::mode::DEEP_CHECK>(buf);
  CHECK(l->x == 1);
  CHECK(l->y == 2);
  CHECK(l->z() == 3);
  CHECK(l->secret() == v.secret());
  CHECK(cista::equal_to<ext::derived>{}(v, *l));
}

// An extension type with a base hashes and serializes like the documented
// cista_members() pattern (test/cpp26_ext_pattern_tu.cc defines the same
// type that way, in another translation unit).
cista::hash_t ext_pattern_type_hash_members();
std::vector<std::uint8_t> ext_pattern_bytes_members();

namespace {
struct pattern_parent {
  std::int32_t x_, y_;
};
struct[[= cista::attr::reflect]] pattern_child : pattern_parent {
  std::int64_t z_;
};
}  // namespace

TEST_CASE("reflection: extension type == cista_members() pattern") {
  CHECK(cista::type_hash<pattern_child>() == ext_pattern_type_hash_members());
  auto c = pattern_child{};
  c.x_ = 1;
  c.y_ = 2;
  c.z_ = 3;
  CHECK(cista::serialize(c) == ext_pattern_bytes_members());
}

// -- bitwise equality ------------------------------------------------------

namespace bitwise {
struct key {
  std::uint64_t a;
  std::uint32_t b, c;
  std::uint16_t d, e;
  std::int8_t f, g, h, i;
};
struct not_bitwise {
  std::uint8_t a;
  std::uint64_t b;  // padding before b
};
struct has_float {
  float f;
  std::uint32_t u;
};
}  // namespace bitwise

TEST_CASE("reflection: bitwise equality") {
  static_assert(cista::detail::is_bitwise_comparable(^^bitwise::key));
  static_assert(!cista::detail::is_bitwise_comparable(^^bitwise::not_bitwise));
  static_assert(!cista::detail::is_bitwise_comparable(^^bitwise::has_float));
  auto a = bitwise::key{1, 2, 3, 4, 5, 6, 7, 8, 9};
  auto b = a;
  CHECK(cista::equal_to<bitwise::key>{}(a, b));
  b.i = 0;
  CHECK(!cista::equal_to<bitwise::key>{}(a, b));
  // -0.0 == 0.0: floats must not be compared bytewise.
  auto f1 = bitwise::has_float{0.0F, 1U};
  auto f2 = bitwise::has_float{-0.0F, 1U};
  CHECK(cista::equal_to<bitwise::has_float>{}(f1, f2));
  CHECK(bytes_of(f1) != bytes_of(f2));
}

// -- schema hash v2 ---------------------------------------------------------

namespace schema_a {
struct pos {
  std::int32_t x;
  std::int32_t y;
};
}  // namespace schema_a
namespace schema_b {
struct pos {  // same layout, members swapped
  std::int32_t y;
  std::int32_t x;
};
}  // namespace schema_b
namespace schema_c {
struct pos {  // same layout, a member renamed
  std::int32_t x;
  std::int32_t z;
};
}  // namespace schema_c

TEST_CASE("reflection: schema hash notices renamed and swapped members") {
  // The type hash cannot tell these apart.
  CHECK(cista::type_hash<schema_a::pos>() == cista::type_hash<schema_b::pos>());
  CHECK(cista::schema_hash_v<schema_a::pos> !=
        cista::schema_hash_v<schema_b::pos>);
  CHECK(cista::schema_hash_v<schema_a::pos> !=
        cista::schema_hash_v<schema_c::pos>);
  CHECK(cista::schema_string<schema_a::pos>().find("x@0") !=
        std::string_view::npos);

  constexpr auto const MODE =
      cista::mode::WITH_SCHEMA_HASH | cista::mode::WITH_INTEGRITY;
  auto const v = schema_a::pos{1, 2};
  auto const buf = cista::serialize<MODE>(v);
  CHECK(cista::deserialize<schema_a::pos, MODE>(buf)->y == 2);
  CHECK_THROWS(cista::deserialize<schema_c::pos, MODE>(buf));
  // Readers without reflection skip the header.
  CHECK(cista::deserialize<schema_a::pos, cista::mode::SKIP_VERSION |
                                              cista::mode::WITH_INTEGRITY>(buf)
            ->x == 1);
}

// -- strict enums -------------------------------------------------------------

namespace enums {
enum class color : std::uint8_t { red = 1, green = 2, blue = 4 };
enum class[[= cista::attr::strict_flags]] perm : std::uint8_t {
  r = 1,
  w = 2,
  x = 4
};
struct pixel {
  [[= cista::attr::strict_enum]] color c;
  perm p;
  color unchecked;
};
}  // namespace enums

TEST_CASE("reflection: strict enums reject unknown values") {
  auto v = enums::pixel{enums::color::green, enums::perm::r,
                        static_cast<enums::color>(99)};
  v.p = static_cast<enums::perm>(3);  // r | w
  auto buf = cista::serialize(v);
  CHECK_NOTHROW(cista::deserialize<enums::pixel>(buf));

  auto bad = buf;
  bad[offsetof(enums::pixel, c)] = 3;  // not an enumerator
  CHECK_THROWS(cista::deserialize<enums::pixel>(bad));
  CHECK_NOTHROW(cista::unchecked_deserialize<enums::pixel>(bad));

  auto bad_flags = buf;
  bad_flags[offsetof(enums::pixel, p)] = 8;  // unknown bit
  CHECK_THROWS(cista::deserialize<enums::pixel>(bad_flags));

  auto vec = data::vector<enums::pixel>{};
  vec.push_back(v);
  auto vbuf = cista::serialize(vec);
  CHECK_NOTHROW(cista::deserialize<data::vector<enums::pixel>>(vbuf));
  vbuf[vbuf.size() - sizeof(enums::pixel) + offsetof(enums::pixel, c)] = 0;
  CHECK_THROWS(cista::deserialize<data::vector<enums::pixel>>(vbuf));
}

// -- schema evolution prototype ---------------------------------------------

namespace evolution {
struct record {
  std::int32_t id;
  [[= cista::attr::since{2}]] double score;
  data::string name;
  [[= cista::attr::since{3}]] std::int64_t created;
};
}  // namespace evolution

TEST_CASE("reflection: read a buffer written by an older version") {
  using v1 = cista::layout_at_version_t<evolution::record, 1>;
  using v2 = cista::layout_at_version_t<evolution::record, 2>;
  static_assert(cista::field_names<v1>().size() == 2U);
  static_assert(cista::field_names<v2>().size() == 3U);

  // A version-1 writer.
  auto old = v1{};
  old.id = 7;
  old.name = "written by version one, long enough for the heap";
  auto const buf = cista::serialize<cista::mode::WITH_SCHEMA_HASH>(old);

  // The version-3 reader picks the layout by the stored schema hash.
  auto const stored = *reinterpret_cast<cista::hash_t const*>(buf.data());
  CHECK(stored == cista::schema_hash_v<v1>);
  CHECK(stored != cista::schema_hash_v<v2>);
  CHECK(stored != cista::schema_hash_v<evolution::record>);
  auto const* l = cista::deserialize<v1, cista::mode::WITH_SCHEMA_HASH>(buf);
  auto const now = cista::migrate<evolution::record>(*l);
  CHECK(now.id == 7);
  CHECK(now.score == 0.0);
  CHECK(now.name == old.name);
  CHECK(now.created == 0);
}

// -- bit-fields in extension types -------------------------------------------

namespace bits {
enum class kind : std::uint8_t { a, b, c };
struct[[= cista::attr::reflect]] packed {
  std::uint32_t id;
  std::uint32_t lo : 3;
  std::uint32_t mid : 7;
  kind k : 2;
  data::string name;
};
struct[[= cista::attr::reflect]] wider {  // same members, other widths
  std::uint32_t id;
  std::uint32_t lo : 4;
  std::uint32_t mid : 6;
  kind k : 2;
  data::string name;
};
}  // namespace bits

TEST_CASE("reflection: bit-fields are copied, compared and hashed") {
  auto v = bits::packed{};
  v.id = 7U;
  v.lo = 5U;
  v.mid = 100U;
  v.k = bits::kind::c;
  v.name = "bit-fields survive the round trip, long enough";

  constexpr auto const MODE =
      cista::mode::WITH_VERSION | cista::mode::WITH_INTEGRITY;
  auto const buf = cista::serialize<MODE>(v);
  auto const* l =
      cista::deserialize<bits::packed, MODE | cista::mode::DEEP_CHECK>(buf);
  CHECK(l->id == 7U);
  CHECK(l->lo == 5U);
  CHECK(l->mid == 100U);
  CHECK(l->k == bits::kind::c);
  CHECK(l->name == v.name);
  CHECK(cista::equal_to<bits::packed>{}(v, *l));

  auto w = v;
  w.mid = 99U;
  CHECK(!cista::equal_to<bits::packed>{}(v, w));
  CHECK(cista::hashing<bits::packed>{}(v) != cista::hashing<bits::packed>{}(w));

  // The widths are part of every hash.
  CHECK(cista::type_hash<bits::packed>() != cista::type_hash<bits::wider>());
  CHECK(cista::static_type_hash<bits::packed>() !=
        cista::static_type_hash<bits::wider>());
  CHECK(cista::schema_hash_v<bits::packed> !=
        cista::schema_hash_v<bits::wider>);
#if CISTA_HAS_CT_TYPE_HASH
  CHECK(cista::type_hash_v<bits::packed> == cista::type_hash<bits::packed>());
#endif
  static_assert(cista::field_names<bits::packed>().size() == 2U);
}

// -- members that share bytes: tail padding, [[no_unique_address]] -----------

namespace shared {
struct[[= cista::attr::reflect]] base {
  base() = default;
  base(std::int32_t a, std::int8_t b) : a_{a}, b_{b} {}
  std::int32_t a_{};
  std::int8_t b_{};
};
struct[[= cista::attr::reflect]] derived : base {
  derived() = default;
  derived(std::int32_t a, std::int8_t b, std::int8_t c, std::int16_t d)
      : base{a, b}, c_{c}, d_{d} {}
  std::int8_t c_{};
  std::int16_t d_{};
};
struct[[= cista::attr::reflect]] twice : derived {  // no padding left
  data::string name_;
};
struct empty {};
struct[[= cista::attr::reflect]] skipped {
  [[no_unique_address]][[= cista::attr::skip]] base cache;
  std::int8_t c;
  [[no_unique_address]][[= cista::attr::skip]] empty e;
};
struct[[= cista::attr::reflect]] skipped_empty {
  [[no_unique_address]][[= cista::attr::skip]] empty e;
  std::int32_t x;
};
struct[[= cista::attr::reflect]] base_with_skip {
  base_with_skip() = default;
  std::int32_t a_{};
  [[no_unique_address]][[= cista::attr::skip]] base cache_{7, 7};
};
struct[[= cista::attr::reflect]] below_skip : base_with_skip {
  std::int8_t c_{};
};
}  // namespace shared

TEST_CASE("reflection: members in the padding of others keep their value") {
  static_assert(sizeof(shared::derived) == 8U);  // c_, d_ in base's padding
  constexpr auto const MODE = cista::mode::ZERO_PADDING;
  auto const d = shared::derived{1, 2, 3, 4};
  auto const buf = cista::serialize<MODE>(d);
  CHECK(buf == cista::serialize(d));  // there is no padding to zero
  auto const* l = cista::deserialize<shared::derived>(buf);
  CHECK(l->a_ == 1);
  CHECK(l->b_ == 2);
  CHECK(l->c_ == 3);
  CHECK(l->d_ == 4);

  auto t = shared::twice{};
  t.a_ = 5;
  t.b_ = 6;
  t.c_ = 7;
  t.d_ = 8;
  t.name_ = "a name that does not fit into the short buffer";
  auto const tbuf = cista::serialize<MODE>(t);
  auto const* tl = cista::deserialize<shared::twice>(tbuf);
  CHECK(tl->c_ == 7);
  CHECK(tl->d_ == 8);
  CHECK(tl->name_ == t.name_);
}

TEST_CASE("reflection: a skipped member clears only its own bytes") {
  auto s = shared::skipped{{1, 2}, 7, {}};
  static_assert(sizeof(s) == 8U);  // c lies in the padding of cache
  auto const buf = cista::serialize(s);
  auto const* l = cista::deserialize<shared::skipped>(buf);
  CHECK(l->c == 7);
  CHECK(l->cache.a_ == 0);
  CHECK(l->cache.b_ == 0);

  auto e = shared::skipped_empty{{}, 0x01020304};
  auto const ebuf = cista::serialize(e);
  CHECK(cista::deserialize<shared::skipped_empty>(ebuf)->x == 0x01020304);

  // The skipped member is in the base, the member in its padding is not.
  auto b = shared::below_skip{};
  b.a_ = 1;
  b.c_ = 9;
  auto const bbuf = cista::serialize(b);
  auto const* bl = cista::deserialize<shared::below_skip>(bbuf);
  CHECK(bl->a_ == 1);
  CHECK(bl->c_ == 9);
  CHECK(bl->cache_.a_ == 0);
}

namespace bits {
struct[[= cista::attr::reflect]] with_skip {
  std::uint32_t a : 8;
  [[= cista::attr::skip]] std::uint32_t b : 12;
  std::uint32_t c : 12;
  std::int32_t x;
};
struct[[= cista::attr::reflect]] skip_at_end {
  std::uint32_t a : 24;
  [[= cista::attr::skip]] std::uint32_t b : 8;
};
struct[[= cista::attr::reflect]] gaps {
  std::uint8_t a : 3;
  std::uint8_t b : 2;
};
struct[[= cista::attr::reflect]] ordered {
  CISTA_COMPARABLE()
  std::uint32_t a : 4;
  std::uint32_t b : 4;
  std::int32_t x;
};
}  // namespace bits

TEST_CASE("reflection: a skipped bit-field clears only its own bits") {
  auto v = bits::with_skip{};
  v.a = 0xA5U;
  v.b = 0xFFFU;
  v.c = 0xBCDU;
  v.x = 0x11223344;
  auto const buf = cista::serialize(v);
  auto const* l = cista::deserialize<bits::with_skip>(buf);
  CHECK(l->a == 0xA5U);
  CHECK(l->b == 0U);
  CHECK(l->c == 0xBCDU);
  CHECK(l->x == 0x11223344);

  auto e = bits::skip_at_end{};
  e.a = 0x123456U;
  e.b = 0xFFU;
  auto const ebuf = cista::serialize(e);
  CHECK(ebuf.size() == sizeof(e));
  CHECK(cista::deserialize<bits::skip_at_end>(ebuf)->a == 0x123456U);
  CHECK(cista::deserialize<bits::skip_at_end>(ebuf)->b == 0U);

  // ZERO_PADDING: the bits that belong to no bit-field.
  auto g = bits::gaps{};
  std::memset(static_cast<void*>(&g), 0xFF, sizeof(g));
  g.a = 5U;
  g.b = 2U;
  auto const gbuf = cista::serialize<cista::mode::ZERO_PADDING>(g);
  CHECK(gbuf[0] == (5U | (2U << 3U)));
}

TEST_CASE("reflection: CISTA_COMPARABLE sees bit-fields") {
  auto a = bits::ordered{};
  auto b = bits::ordered{};
  CHECK(a == b);
  a.a = 1U;
  b.a = 2U;
  CHECK(a != b);
  CHECK(!(a == b));
  CHECK(a < b);
  CHECK(b >= a);
  auto const c = a;
  CHECK(c == a);
}

// -- user overloads for Cista's own templates ---------------------------------

namespace overload {
struct item {
  std::uint32_t v;
};
struct tag {};
using secret = cista::strong<std::uint32_t, tag>;
using pair_of_items = data::array<item, 2>;

struct member {
  std::uint32_t v;
};
inline int member_calls = 0;
template <typename Target, cista::mode M>
void serialize(cista::serialization_context<Target, M>& c, member const*,
               cista::offset_t const pos) {
  ++member_calls;
  c.write(pos, std::uint32_t{0U});
}

inline int ser_calls = 0;
inline int check_calls = 0;
template <typename Ctx>
void serialize(Ctx& c, pair_of_items const*, cista::offset_t const pos) {
  ++ser_calls;
  c.write(pos, std::uint64_t{0U});
}
template <typename Ctx>
void check_state(Ctx const&, pair_of_items*) {
  ++check_calls;
}
// Replaces Cista's check of the element block.
inline int vec_checks = 0;
template <typename Ctx>
void check_state(Ctx const&, data::vector<item>*) {
  ++vec_checks;
}

// Replaces the check of a pointer, which is also the check of its target.
struct target {
  std::uint32_t v;
};
struct long_target {
  data::string s;
};
template <typename Ctx>
void check_state(Ctx const&, data::ptr<target>*) {}
template <typename Ctx>
void check_state(Ctx const&, data::ptr<long_target>*) {}

struct root {
  pair_of_items items;
  data::vector<pair_of_items> more;
  member m;
};
struct bad_vec {
  data::vector<item> v;
};

union either {
  either() : i{0U} {}
  either(either const& o) : i{o.i} {}
  ~either() {}
  data::ptr<item> p;
  std::uint64_t i;
};
template <typename Ctx>
void serialize(Ctx& c, either const* o, cista::offset_t const pos) {
  serialize(c, &o->p, pos);
}
struct with_union {
  data::unique_ptr<item> target;
  either e;
};

// Visits an object that is not part of *el.
struct outside {
  std::uint32_t n;
  std::uint32_t distance;
};
template <typename Ctx, typename Fn>
void recurse(Ctx&, outside* el, Fn&& fn) {
  fn(reinterpret_cast<data::string*>(reinterpret_cast<std::uint8_t*>(el) +
                                     el->distance));
}
}  // namespace overload

TEST_CASE("reflection: user overloads for a Cista container are called") {
  using ctx_t =
      cista::serialization_context<cista::buf<>, cista::mode::NONE, false>;
  using des_t = cista::deserialization_context<cista::mode::NONE>;
  static_assert(!cista::detail::ser_verbatim_v<ctx_t, overload::pair_of_items>);
  static_assert(!cista::detail::des_verbatim_v<des_t, overload::pair_of_items>);

  auto r = overload::root{};
  r.items[0].v = 42U;
  r.more.emplace_back(r.items);
  r.more.emplace_back(r.items);
  r.m.v = 43U;
  overload::ser_calls = overload::check_calls = overload::member_calls = 0;
  auto const buf = cista::serialize(r);
  CHECK(overload::ser_calls == 3);
  CHECK(overload::member_calls == 1);  // serialization_context<Target, Mode>&
  auto const* l = cista::deserialize<overload::root>(buf);
  CHECK(overload::check_calls == 3);
  CHECK(l->items[0].v == 0U);
  CHECK(l->more[1][0].v == 0U);
  CHECK(l->m.v == 0U);
}

TEST_CASE("reflection: a custom check_state does not remove bounds checks") {
  using des_t = cista::deserialization_context<cista::mode::NONE>;
  using vec_t = data::vector<overload::item>;
  static_assert(!cista::detail::des_skip_children<des_t, vec_t>());
#if !defined(CISTA_NO_CHECK_ELISION)
  static_assert(
      cista::detail::des_children_checked_v<des_t, data::vector<int>>);
#endif
  static_assert(!cista::detail::des_children_checked_v<des_t, vec_t>);

  auto b = overload::bad_vec{};
  b.v.emplace_back(overload::item{1U});
  b.v.emplace_back(overload::item{2U});
  auto buf = cista::serialize(b);
  overload::vec_checks = 0;
  CHECK_NOTHROW(cista::deserialize<overload::bad_vec>(buf));
  CHECK(overload::vec_checks == 1);
  auto const too_many = std::uint32_t{1000U};
  std::memcpy(&buf[offsetof(overload::bad_vec, v) + 8U], &too_many, 4U);
  CHECK_THROWS(cista::deserialize<overload::bad_vec>(buf));

  // The hooks of the pointer inside a unique_ptr check its target.
  auto const unique = [](auto&& p) {
    auto pbuf = cista::serialize(p);
    CHECK_NOTHROW(cista::deserialize<cista::decay_t<decltype(p)>>(pbuf));
    auto const far = std::int64_t{1} << 30U;
    std::memcpy(pbuf.data(), &far, sizeof(far));
    CHECK_THROWS(cista::deserialize<cista::decay_t<decltype(p)>>(pbuf));
  };
  unique(data::make_unique<overload::target>(overload::target{1U}));
  unique(data::make_unique<overload::long_target>());
  unique(data::make_unique<std::uint32_t>(1U));

  // A custom recurse may leave the object: its targets are checked.
  auto o = overload::outside{1U, 1U << 20U};
  auto const obuf = cista::serialize(o);
  CHECK_THROWS(cista::deserialize<overload::outside>(obuf));
}

TEST_CASE("reflection: a pointer behind a union with a custom serializer") {
  auto w = overload::with_union{};
  w.target = data::make_unique<overload::item>(overload::item{5U});
  w.e.p = w.target.get();
  auto const buf = cista::serialize(w);
  auto const* l = cista::unchecked_deserialize<overload::with_union>(
      const_cast<std::uint8_t*>(buf.data()),
      const_cast<std::uint8_t*>(buf.data()) + buf.size());
  REQUIRE(l->e.p != nullptr);
  CHECK(l->e.p->v == 5U);
}

namespace hash_overload {
struct tag {};
struct by_value {
  std::int32_t x;
};
inline cista::hash_t type_hash(by_value, cista::hash_t const h,
                               std::map<cista::hash_t, unsigned>&) noexcept {
  return cista::hash_combine(h, 4711U);
}
enum class kind : std::uint8_t { a, b };
inline cista::hash_t type_hash(kind, cista::hash_t const h,
                               std::map<cista::hash_t, unsigned>&) noexcept {
  return cista::hash_combine(h, 4712U);
}
inline cista::hash_t type_hash(cista::strong<std::int32_t, tag> const&,
                               cista::hash_t const h,
                               std::map<cista::hash_t, unsigned>&) noexcept {
  return cista::hash_combine(h, 4713U);
}
template <typename T>
struct holder {
  std::int32_t a;
  T t;
};
}  // namespace hash_overload

TEST_CASE("reflection: WITH_VERSION writes type_hash<T>() for overloads") {
  auto const same = []<typename T>(T const& x) {
#if CISTA_HAS_CT_TYPE_HASH
    static_assert(!cista::has_ct_type_hash_v<T>);
#endif
    auto const buf = cista::serialize<cista::mode::WITH_VERSION>(x);
    auto written = cista::hash_t{};
    std::memcpy(&written, buf.data(), sizeof(written));
    auto visited = cista::type_hash_map_t{};
    return written == cista::type_hash<T>() &&
           written == cista::detail::combine_offset_size(
                          cista::type_hash(x, cista::BASE_HASH, visited));
  };
  using namespace hash_overload;
  CHECK(same(holder<by_value>{}));
  CHECK(same(holder<kind>{}));
  CHECK(same(holder<cista::strong<std::int32_t, hash_overload::tag>>{}));
  CHECK(same(holder<data::vector<by_value>>{}));
#if CISTA_HAS_CT_TYPE_HASH
  static_assert(
      cista::has_ct_type_hash_v<holder<cista::strong<std::int64_t, tag>>>);
#endif
}

// -- strict enums wherever they are stored ------------------------------------

namespace enums {
enum class[[= cista::attr::strict_enum]] shade : std::uint8_t { dark, light };
struct strong_tag {};
using strong_shade = cista::strong<shade, strong_tag>;
struct in_c_array {
  shade s[2];
};
struct in_nested_array {
  shade s[2][2];
};
struct in_vector {
  data::vector<shade> s;
};
struct in_key {
  data::hash_map<shade, std::int32_t> s;
};
struct[[= cista::attr::reflect]] in_bits {
  shade s : 4;
  std::int32_t x;
};
struct in_members {
  auto cista_members() { return std::tie(s, x); }
  shade s;
  std::int32_t x;
};
struct member_array {  // annotated member, plain enum
  [[= cista::attr::strict_enum]] color c[2];
};
struct[[= cista::attr::reflect]] member_bits {
  [[= cista::attr::strict_enum]] color c : 4;
};
enum class[[= cista::attr::strict_flags]] toggle : bool { off, on };
struct with_toggle {
  toggle t;
};
}  // namespace enums

TEST_CASE("reflection: strict enums are checked wherever they are stored") {
  using enums::shade;
  // `good` and `bad` are the same type, `bad` with a value that has no name.
  auto const check = [](auto const& good, auto const& bad) {
    using T = cista::decay_t<decltype(good)>;
    auto const g = cista::serialize(good);
    CHECK_NOTHROW(cista::deserialize<T>(g));
    CHECK_NOTHROW(cista::deserialize<T, cista::mode::DEEP_CHECK>(g));
    auto b = cista::serialize(bad);
    CHECK_THROWS(cista::deserialize<T>(b));
    CHECK_THROWS(cista::deserialize<T, cista::mode::DEEP_CHECK>(b));
    CHECK_NOTHROW(cista::unchecked_deserialize<T>(b));
  };
  auto const x = static_cast<shade>(9);
  check(shade::light, x);
  check(enums::strong_shade{shade::light}, enums::strong_shade{x});
  check(enums::in_c_array{{shade::dark, shade::light}},
        enums::in_c_array{{shade::dark, x}});
  check(enums::in_nested_array{{{shade::dark}, {shade::light}}},
        enums::in_nested_array{{{shade::dark}, {shade::light, x}}});
  check(data::array<shade, 2>{shade::dark, shade::light},
        data::array<shade, 2>{shade::dark, x});
  check(cista::pair<std::int32_t, shade>{1, shade::dark},
        cista::pair<std::int32_t, shade>{1, x});
  check(cista::optional<shade>{shade::dark}, cista::optional<shade>{x});
  check(data::variant<std::int32_t, shade>{shade::dark},
        data::variant<std::int32_t, shade>{x});
  check(enums::in_members{shade::dark, 1}, enums::in_members{x, 1});

  auto good = enums::in_vector{};
  auto bad = enums::in_vector{};
  good.s.push_back(shade::light);
  bad.s.push_back(x);
  check(good, bad);

  auto good_key = enums::in_key{};
  auto bad_key = enums::in_key{};
  good_key.s[shade::light] = 1;
  bad_key.s[x] = 1;
  check(good_key, bad_key);

  auto good_bits = enums::in_bits{};
  auto bad_bits = enums::in_bits{};
  bad_bits.s = x;
  check(good_bits, bad_bits);

  using enums::color;
  check(enums::member_array{{color::red, color::blue}},
        enums::member_array{{color::red, static_cast<color>(3)}});
  auto good_mbits = enums::member_bits{};
  auto bad_mbits = enums::member_bits{};
  good_mbits.c = color::blue;
  bad_mbits.c = static_cast<color>(3);
  check(good_mbits, bad_mbits);

  // Flags over bool: the complement of the known bits must not wrap around.
  auto const on = enums::with_toggle{enums::toggle::on};
  auto const tbuf = cista::serialize(on);
  CHECK_NOTHROW(cista::deserialize<enums::with_toggle>(tbuf));

  // Containers of plain enums are still skipped as a block.
  using des_t = cista::deserialization_context<cista::mode::NONE>;
#if !defined(CISTA_NO_VERBATIM)
  static_assert(cista::detail::des_verbatim_v<des_t, color>);
#endif
  static_assert(!cista::detail::des_verbatim_v<des_t, shade>);
}

// -- schema hash of types that are not plain structs --------------------------

namespace schema_x {
template <typename T>
struct point {
  T x, y;
};
struct members {
  auto cista_members() { return std::tie(a_, b_); }
  members() = default;
  std::int32_t a_{}, b_{};
};
struct with_union {
  union number {
    std::int32_t i;
    float f;
  } n;
};
struct custom {
  custom() = default;
  std::int32_t a_{}, b_{};
};
}  // namespace schema_x
namespace schema_y {  // the same types with members swapped or renamed
template <typename T>
struct point {
  T y, x;
};
struct members {
  auto cista_members() { return std::tie(a_, b_); }
  members() = default;
  std::int32_t b_{}, a_{};
};
struct with_union {
  union number {
    std::int32_t j;
    float f;
  } n;
};
struct custom {
  custom() = default;
  std::int32_t b_{}, a_{};
};
}  // namespace schema_y
namespace schema_x {
struct[[= cista::attr::reflect]] anonymous {
  std::int32_t kind;
  union {
    std::int32_t i;
    float f;
  };
};
struct recursive {
  recursive() = default;
  auto cista_members() { return std::tie(next_, v_); }
  data::vector<recursive> next_;
  std::int32_t v_{};
};
}  // namespace schema_x

namespace {
// The schema text without the namespace, which differs on purpose.
template <typename T>
std::string schema_without(std::string const& ns) {
  auto s = std::string{cista::schema_string<T>()};
  for (auto p = s.find(ns); p != std::string::npos; p = s.find(ns)) {
    s.erase(p, ns.size());
  }
  return s;
}
}  // namespace

TEST_CASE("reflection: schema hash describes the members of every user type") {
  auto const differ = []<typename A, typename B>(A const*, B const*) {
    return schema_without<A>("schema_x::") != schema_without<B>("schema_y::");
  };
  using std::declval;
  CHECK(differ(static_cast<schema_x::point<int> const*>(nullptr),
               static_cast<schema_y::point<int> const*>(nullptr)));
  CHECK(differ(static_cast<schema_x::members const*>(nullptr),
               static_cast<schema_y::members const*>(nullptr)));
  CHECK(differ(static_cast<schema_x::with_union const*>(nullptr),
               static_cast<schema_y::with_union const*>(nullptr)));
  CHECK(differ(static_cast<schema_x::custom const*>(nullptr),
               static_cast<schema_y::custom const*>(nullptr)));
  CHECK(differ(static_cast<data::vector<schema_x::members> const*>(nullptr),
               static_cast<data::vector<schema_y::members> const*>(nullptr)));

  constexpr auto const MODE = cista::mode::WITH_SCHEMA_HASH;
  auto a = schema_x::anonymous{};
  a.kind = 1;
  a.i = 7;
  auto const buf = cista::serialize<MODE>(a);
  CHECK(cista::deserialize<schema_x::anonymous, MODE>(buf)->i == 7);
  CHECK(cista::schema_hash_v<schema_x::recursive> != 0U);
}

// -- schema evolution: the old layout is reproduced exactly -------------------

namespace evolution {
struct[[= cista::attr::reflect]] old_state {
  std::int32_t id;
  [[= cista::attr::skip]] std::int64_t cache;
  alignas(16) std::int32_t aligned;
  std::uint32_t flags : 5;
  [[= cista::attr::skip]] std::uint32_t scratch : 3;
  std::uint32_t mode : 8;
  [[no_unique_address]] shared::base b;
  std::int8_t c;
};
struct[[= cista::attr::reflect]] state {
  std::int32_t id;
  [[= cista::attr::skip]] std::int64_t cache;
  alignas(16) std::int32_t aligned;
  std::uint32_t flags : 5;
  [[= cista::attr::skip]] std::uint32_t scratch : 3;
  std::uint32_t mode : 8;
  [[no_unique_address]] shared::base b;
  std::int8_t c;
  [[= cista::attr::since{2}]] std::int64_t added;
};
struct alignas(32) wide {
  std::int32_t a;
  [[= cista::attr::since{2}]] std::int32_t b;
};
}  // namespace evolution

TEST_CASE("reflection: skipped, aligned and bit-field members in old layouts") {
  using v1 = cista::layout_at_version_t<evolution::state, 1>;
  static_assert(sizeof(v1) == sizeof(evolution::old_state));
  static_assert(cista::field_names<v1>().size() ==
                cista::field_names<evolution::old_state>().size());
  static_assert(alignof(cista::layout_at_version_t<evolution::wide, 1>) == 32U);

  auto o = evolution::old_state{};
  o.id = 1;
  o.cache = 2;
  o.aligned = 3;
  o.flags = 4U;
  o.scratch = 5U;
  o.mode = 6U;
  o.b = shared::base{7, 8};
  o.c = 9;
  auto const buf = cista::serialize(o);
  auto const* l = cista::deserialize<v1>(buf);
  auto const now = cista::migrate<evolution::state>(*l);
  CHECK(now.id == 1);
  CHECK(now.cache == 0);
  CHECK(now.aligned == 3);
  CHECK(now.flags == 4U);
  CHECK(now.scratch == 0U);
  CHECK(now.mode == 6U);
  CHECK(now.b.a_ == 7);
  CHECK(now.b.b_ == 8);
  CHECK(now.c == 9);
  CHECK(now.added == 0);
}

// -- what the engine leaves out when loading ----------------------------------

namespace second_pass {
struct hooked {
  std::int32_t x;
};
inline int calls = 0;
template <typename Ctx>
void check_state(Ctx const&, hooked*) {
  ++calls;
}
struct root {
  data::vector<data::string> v;
  hooked h;
};
}  // namespace second_pass

TEST_CASE("reflection: the second pass of DEEP_CHECK") {
  using cista::detail::needs_second_pass_v;
  using ctx_t = cista::deep_check_context<cista::mode::DEEP_CHECK |
                                          cista::mode::_PHASE_II>;
#if !defined(CISTA_NO_PTR_ELISION)
  static_assert(!needs_second_pass_v<ctx_t, reach::no_ptr>);
  static_assert(!needs_second_pass_v<ctx_t, reach::tree>);
#endif
  static_assert(needs_second_pass_v<ctx_t, reach::with_ptr>);
  static_assert(needs_second_pass_v<ctx_t, second_pass::root>);

  // A user hook sees both passes, as without the engine.
  auto r = second_pass::root{};
  r.v.emplace_back("some string that is too long for the short form");
  auto const buf = cista::serialize(r);
  second_pass::calls = 0;
  cista::deserialize<second_pass::root, cista::mode::DEEP_CHECK>(buf);
  CHECK(second_pass::calls == 2);
}

TEST_CASE("reflection: indexed elements are loaded as a block") {
#if !defined(CISTA_NO_VERBATIM)
  using des_t = cista::deserialization_context<cista::mode::NONE>;
  static_assert(
      cista::detail::des_verbatim_v<des_t, cista::indexed<bitwise::key>>);
  static_assert(
      !cista::detail::des_verbatim_v<des_t, cista::indexed<reach::with_ptr>>);
#endif
  struct root {
    data::vector<cista::indexed<bitwise::key>> keys;
    data::ptr<cista::indexed<bitwise::key>> p;
  };
  auto r = root{};
  r.keys.resize(3U);
  r.keys[1].a = 11U;
  r.p = &r.keys[1];
  auto const buf = cista::serialize(r);
  auto const* l = cista::deserialize<root, cista::mode::DEEP_CHECK>(buf);
  CHECK(l->p == &l->keys[1]);
  CHECK(l->p->a == 11U);
}

#endif  // CISTA_HAS_REFLECTION
