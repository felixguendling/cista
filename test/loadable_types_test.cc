#include "doctest.h"

#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/serialization.h"
#endif

// Loading a class that Cista cannot read is a compile error, unless there is a
// function for it (see test/compile_fail/load_*.cc for the errors). In every
// build, one function is enough.

namespace data = cista::offset;

namespace loadable {

constexpr auto const kLong = "a string that does not fit into the short buffer";

// Cista cannot read any of these: they have private members and constructors.
template <int I>
struct unreadable {
  unreadable() = default;
  explicit unreadable(std::int32_t const x) : x_{x} {}
  std::int32_t get() const { return x_; }
  void set(std::int32_t const x) { x_ = x; }

private:
  std::int32_t x_{0};
};

using only_serialize = unreadable<0>;
using with_convert = unreadable<1>;
using with_check_state = unreadable<2>;
using with_recurse = unreadable<3>;
using with_deserialize = unreadable<4>;

template <typename Ctx, int I>
void serialize(Ctx&, unreadable<I> const*, cista::offset_t) {}

template <typename Ctx>
void convert_endian_and_ptr(Ctx const&, with_convert* el) {
  el->set(el->get() + 1);
}

template <typename Ctx>
void check_state(Ctx const& c, with_check_state* el) {
  c.require(el->get() == 2, "with_check_state");
}

template <typename Ctx, typename Fn>
void recurse(Ctx&, with_recurse* el, Fn&&) {
  el->set(el->get() + 1);
}

template <typename Ctx>
void deserialize(Ctx const&, with_deserialize* el) {
  el->set(el->get() + 1);
}

// The value of a strong<> that Cista cannot read.
class quiet_value {
public:
  quiet_value() = default;
  explicit quiet_value(std::int32_t const x) : x_{x} {}
  std::int32_t get() const { return x_; }

private:
  std::int32_t x_{0};
};

struct root {
  only_serialize a_;
  with_convert b_;
  with_check_state c_;
  with_recurse d_;
  with_deserialize e_;
};

struct holder {
  data::vector<only_serialize> a_;
  data::vector<with_convert> b_;
  data::vector<with_check_state> c_;
  data::vector<with_recurse> d_;
  data::vector<with_deserialize> e_;
};

// The same without a serialize() that would make them loadable.
struct quiet {
  explicit quiet(int);

private:
  int x_;
};
struct quiet_convert : quiet {
  using quiet::quiet;
};
struct quiet_check_state : quiet {
  using quiet::quiet;
};
struct quiet_recurse : quiet {
  using quiet::quiet;
};
struct quiet_deserialize : quiet {
  using quiet::quiet;
};

struct quiet_serialize : quiet {
  using quiet::quiet;
};
struct quiet_serialize_mutable : quiet {
  using quiet::quiet;
};
struct quiet_serialize_context : quiet {
  using quiet::quiet;
};
struct quiet_serialize_mmap : quiet {
  using quiet::quiet;
};
struct quiet_serialize_file : quiet {
  using quiet::quiet;
};
struct quiet_serialize_none : quiet {
  using quiet::quiet;
};
struct quiet_serialize_version : quiet {
  using quiet::quiet;
};
struct quiet_serialize_auto : quiet {
  using quiet::quiet;
};
struct quiet_serialize_auto_mode : quiet {
  using quiet::quiet;
};
struct quiet_serialize_own : quiet {
  using quiet::quiet;
};
struct quiet_serialize_own_checked : quiet {
  using quiet::quiet;
};

struct quiet_serialize_auto_own : quiet {
  using quiet::quiet;
};

// A target that Cista does not know.
struct own_target : cista::buf<cista::byte_buf> {
  void write_own(cista::offset_t const pos) {
    write(static_cast<std::size_t>(pos), ~std::uint64_t{0U});
  }
};

template <typename Ctx>
void serialize(Ctx&, quiet_serialize const*, cista::offset_t);
template <typename Ctx>
void serialize(Ctx&, quiet_serialize_mutable*, cista::offset_t);
template <typename Target, cista::mode Mode>
void serialize(cista::serialization_context<Target, Mode>&,
               quiet_serialize_context const*, cista::offset_t);
// For one target or one mode only.
template <cista::mode Mode>
void serialize(cista::serialization_context<cista::buf<cista::mmap>, Mode>&,
               quiet_serialize_mmap const*, cista::offset_t);
void serialize(cista::serialization_context<cista::file, cista::mode::NONE>&,
               quiet_serialize_file const*, cista::offset_t);
template <typename Target>
void serialize(cista::serialization_context<Target, cista::mode::NONE>&,
               quiet_serialize_none const*, cista::offset_t);
template <typename Target>
void serialize(cista::serialization_context<Target, cista::mode::WITH_VERSION>&,
               quiet_serialize_version const*, cista::offset_t);
// The question instantiates a function that returns auto: only for a target
// that it supports.
template <typename Ctx>
auto serialize(Ctx& c, quiet_serialize_auto const*, cista::offset_t const pos) {
  static_assert(std::is_same_v<decltype(c.t_), cista::buf<cista::byte_buf>&>);
  c.write(pos, std::int32_t{0});
}
// The same for a mode: nobody saves with flags that only loading has.
template <typename Ctx>
auto serialize(Ctx& c, quiet_serialize_auto_mode const*,
               cista::offset_t const pos) {
  static_assert(!cista::is_mode_enabled(Ctx::MODE, cista::mode::UNCHECKED) &&
                !cista::is_mode_enabled(Ctx::MODE, cista::mode::DEEP_CHECK));
  c.write(pos, std::int32_t{0});
}
template <cista::mode Mode>
void serialize(cista::serialization_context<own_target, Mode>&,
               quiet_serialize_own const*, cista::offset_t);
template <cista::mode Mode>
void serialize(cista::serialization_context<own_target, Mode>&,
               quiet_serialize_own_checked const*, cista::offset_t);
template <typename Ctx>
void check_state(Ctx const&, quiet_serialize_own_checked*);
// Does not compile for a target of Cista: with a check_state, nothing asks.
template <typename Ctx>
auto serialize(Ctx& c, quiet_serialize_auto_own const*,
               cista::offset_t const pos) {
  c.t_.write_own(pos);
}
template <typename Ctx>
void check_state(Ctx const&, quiet_serialize_auto_own*);
template <typename Ctx>
void convert_endian_and_ptr(Ctx const&, quiet_convert*);
template <typename Ctx>
void check_state(Ctx const&, quiet_check_state*);
template <typename Ctx, typename Fn>
void recurse(Ctx&, quiet_recurse*, Fn&&);
template <cista::mode Mode>
void deserialize(cista::deserialization_context<Mode> const&,
                 quiet_deserialize*);

template <typename T>
constexpr bool loadable_v = cista::detail::can_be_loaded<
    cista::deserialization_context<cista::mode::NONE>, T>();

static_assert(!loadable_v<quiet>);
static_assert(loadable_v<quiet_convert>);
static_assert(loadable_v<quiet_check_state>);
static_assert(loadable_v<quiet_recurse>);
static_assert(loadable_v<quiet_deserialize>);
static_assert(loadable_v<quiet_serialize>);
static_assert(loadable_v<quiet_serialize_mutable>);
static_assert(loadable_v<quiet_serialize_context>);
static_assert(loadable_v<quiet_serialize_mmap>);
static_assert(loadable_v<quiet_serialize_file>);
static_assert(loadable_v<quiet_serialize_none>);
static_assert(!loadable_v<quiet_serialize_version>);
static_assert(loadable_v<quiet_serialize_auto>);
static_assert(loadable_v<quiet_serialize_auto_mode>);
// Loading cannot know every target: another function has to say it.
static_assert(!loadable_v<quiet_serialize_own>);
static_assert(loadable_v<quiet_serialize_own_checked>);
static_assert(loadable_v<quiet_serialize_auto_own>);

// The mode for loading has flags that saving does not have.
template <typename T, cista::mode Mode>
constexpr bool loadable_in_v =
    cista::detail::can_be_loaded<cista::deserialization_context<Mode>, T>();

constexpr auto const kLoadFlags =
    cista::mode::DEEP_CHECK | cista::mode::_CONST | cista::mode::_PHASE_II;
static_assert(loadable_in_v<quiet_serialize_none, kLoadFlags>);
static_assert(loadable_in_v<quiet_serialize_mmap, kLoadFlags>);
static_assert(loadable_in_v<quiet_serialize_version,
                            cista::mode::WITH_VERSION | kLoadFlags>);
static_assert(!loadable_in_v<quiet, kLoadFlags>);
static_assert(loadable_in_v<quiet_serialize_auto_mode, kLoadFlags>);
static_assert(loadable_in_v<quiet_serialize_auto_mode, cista::mode::UNCHECKED>);
static_assert(loadable_in_v<quiet_serialize_auto_mode,
                            cista::mode::WITH_VERSION | kLoadFlags>);

// Everything else that has no function for each hook.
static_assert(loadable_v<int>);
static_assert(loadable_v<data::string>);
static_assert(loadable_v<data::cstring>);
static_assert(loadable_v<data::string_view>);
static_assert(loadable_v<data::bitvec>);
static_assert(loadable_v<data::unique_ptr<int>>);
static_assert(loadable_v<data::hash_map<int, int>>);
static_assert(loadable_v<cista::strong<int, struct a_>>);
static_assert(loadable_v<cista::strong<data::string, struct b_>>);
static_assert(loadable_v<cista::optional<int>>);

using name = cista::strong<data::string, struct name_>;
using weight = cista::strong<double, struct weight_>;
using strong_ptr = cista::strong<data::ptr<std::int32_t>, struct strong_ptr_>;

// Functions of the user for a strong<>: they are responsible for its value.
struct converted_ {};
struct encoded_ {};
struct opaque_ {};
struct counted_ {};
using converted = cista::strong<data::string, converted_>;
using encoded = cista::strong<data::string, encoded_>;
using opaque = cista::strong<quiet_value, opaque_>;
using counted = cista::strong<data::string, counted_>;

// Converts the value itself.
template <typename Ctx>
void convert_endian_and_ptr(Ctx const& c, converted* el) {
  convert_endian_and_ptr(c, &el->v_);
}

// Saves something that is not a string.
template <typename Ctx>
void serialize(Ctx& c, encoded const* el, cista::offset_t const pos) {
  c.write(pos, ~std::uint64_t{0U});
  c.write(pos + 8, static_cast<std::uint64_t>(el->v_.size()));
}

// Cista cannot read the value.
template <typename Ctx>
void serialize(Ctx&, opaque const*, cista::offset_t) {}

// Loads the value itself.
template <typename Ctx>
void deserialize(Ctx const& c, counted* el) {
  deserialize(c, &el->v_);
}

// Saves something that is not a string, but only to a target of its own.
// Loading cannot find these functions: without check_state, it loads a string.
struct own_ {};
struct own_checked_ {};
using own = cista::strong<data::string, own_>;
using own_checked = cista::strong<data::string, own_checked_>;

template <cista::mode Mode>
void serialize(cista::serialization_context<own_target, Mode>& c, own const*,
               cista::offset_t const pos) {
  c.write(pos, ~std::uint64_t{0U});
}
template <cista::mode Mode>
void serialize(cista::serialization_context<own_target, Mode>& c,
               own_checked const*, cista::offset_t const pos) {
  c.write(pos, ~std::uint64_t{0U});
}
template <typename Ctx>
void check_state(Ctx const&, own_checked*) {}

struct own_auto_ {};
using own_auto = cista::strong<data::string, own_auto_>;

template <typename Ctx>
auto serialize(Ctx& c, own_auto const*, cista::offset_t const pos) {
  c.t_.write_own(pos);
}
template <typename Ctx>
void check_state(Ctx const&, own_auto*) {}

// A check_state replaces the check of the value. With a recurse that visits the
// value, it is an additional one.
struct validated_ {};
struct replaced_ {};
using validated = cista::strong<data::string, validated_>;
using replaced = cista::strong<data::string, replaced_>;

template <typename Ctx>
void check_state(Ctx const& c, validated* el) {
  c.require(!el->v_.empty(), "validated");
}
template <typename Ctx, typename Fn>
void recurse(Ctx&, validated* el, Fn&& fn) {
  fn(&el->v_);
}
template <typename Ctx>
void check_state(Ctx const& c, replaced* el) {
  c.require(!el->v_.empty(), "replaced");
}

struct user_strongs {
  converted converted_;
  encoded encoded_;
  opaque opaque_;
  counted counted_;
};

struct strongs {
  name name_;
  weight weight_;
  data::vector<name> names_;
  data::unique_ptr<std::int32_t> target_;
  strong_ptr link_;
};

}  // namespace loadable

TEST_CASE("loadable types: one function for a type is enough") {
  using namespace loadable;
  auto r = root{only_serialize{0}, with_convert{1}, with_check_state{2},
                with_recurse{3}, with_deserialize{4}};
  auto buf = cista::serialize(r);
  auto const* l = cista::deserialize<root>(buf);
  CHECK(l->a_.get() == 0);
  CHECK(l->b_.get() == 2);
  CHECK(l->c_.get() == 2);
  CHECK(l->d_.get() == 4);
  CHECK(l->e_.get() == 5);

  r.c_.set(3);
  auto rejected = cista::serialize(r);
  CHECK_THROWS(cista::deserialize<root>(rejected));
}

TEST_CASE("loadable types: one function is enough in a container") {
  using namespace loadable;
  auto h = holder{};
  h.a_.emplace_back(0);
  h.b_.emplace_back(1);
  h.c_.emplace_back(2);
  h.d_.emplace_back(3);
  h.e_.emplace_back(4);
  auto buf = cista::serialize(h);
  auto const* l = cista::deserialize<holder>(buf);
  CHECK(l->a_.at(0).get() == 0);
  CHECK(l->b_.at(0).get() == 2);
  CHECK(l->c_.at(0).get() == 2);
  CHECK(l->d_.at(0).get() == 4);
  CHECK(l->e_.at(0).get() == 5);
}

TEST_CASE("the value of a strong is loaded") {
  using namespace loadable;
  auto s = strongs{};
  s.name_ = name{data::string{kLong}};
  s.weight_ = weight{1.5};
  s.names_.emplace_back(data::string{kLong});
  s.target_ = data::make_unique<std::int32_t>(7);
  s.link_.v_ = s.target_.get();

  auto const check = [](strongs const& l) {
    CHECK(l.name_.v_ == kLong);
    CHECK(l.weight_.v_ == 1.5);
    REQUIRE(l.names_.size() == 1U);
    CHECK(l.names_.at(0).v_ == kLong);
    CHECK(l.link_.v_.get() == l.target_.get());
    CHECK(*l.link_.v_ == 7);
  };

  SUBCASE("as it is") {
    auto buf = cista::serialize(s);
    check(*cista::deserialize<strongs>(buf));
  }

  SUBCASE("DEEP_CHECK") {
    auto buf = cista::serialize(s);
    check(*cista::deserialize<strongs, cista::mode::DEEP_CHECK>(buf));
  }

  SUBCASE("big endian") {
    constexpr auto const MODE = cista::mode::SERIALIZE_BIG_ENDIAN;
    auto buf = cista::serialize<MODE>(s);
    auto const* l = cista::deserialize<strongs, MODE>(buf);
    CHECK(l->name_.v_ == kLong);
    CHECK(l->names_.at(0).v_ == kLong);
    CHECK(l->link_.v_.get() == l->target_.get());
  }
}

TEST_CASE("the value of a strong is checked") {
  using namespace loadable;
  auto s = strongs{};
  s.name_ = name{data::string{kLong}};
  s.names_.emplace_back(data::string{kLong});

  SUBCASE("string of a member") {
    auto buf = cista::serialize(s);
    reinterpret_cast<strongs*>(buf.data())->name_.v_.h_.size_ = 1U << 30U;
    CHECK_THROWS(cista::deserialize<strongs>(buf));
  }

  SUBCASE("string of an element") {
    auto buf = cista::serialize(s);
    auto* const l = cista::deserialize<strongs>(buf);
    l->names_.at(0).v_.h_.size_ = 1U << 30U;
    CHECK_THROWS(cista::deserialize<strongs>(buf));
  }

  SUBCASE("pointer") {
    auto buf = cista::serialize(s);
    auto* const l = reinterpret_cast<strongs*>(buf.data());
    l->link_.v_.offset_ = 1 << 30;
    CHECK_THROWS(cista::deserialize<strongs>(buf));
  }
}

TEST_CASE("a function for a strong is responsible for its value") {
  using namespace loadable;
  auto s = user_strongs{};
  s.converted_ = converted{data::string{kLong}};
  s.encoded_ = encoded{data::string{kLong}};
  s.opaque_.v_ = quiet_value{3};
  s.counted_ = counted{data::string{kLong}};

  auto const check = [](user_strongs const& l) {
    CHECK(l.converted_.v_ == kLong);
    auto size = std::uint64_t{0U};
    std::memcpy(&size, reinterpret_cast<char const*>(&l.encoded_) + 8, 8U);
    CHECK(size != 0U);
    CHECK(l.opaque_.v_.get() == 3);
    CHECK(l.counted_.v_ == kLong);
  };

  SUBCASE("as it is") {
    auto buf = cista::serialize(s);
    check(*cista::deserialize<user_strongs>(buf));
  }

  // Converting a value twice would restore the wrong byte order.
  SUBCASE("big endian") {
    constexpr auto const MODE = cista::mode::SERIALIZE_BIG_ENDIAN;
    auto buf = cista::serialize<MODE>(s);
    check(*cista::deserialize<user_strongs, MODE>(buf));
  }

  SUBCASE("DEEP_CHECK") {
    auto buf = cista::serialize(s);
    check(*cista::deserialize<user_strongs, cista::mode::DEEP_CHECK>(buf));
  }
}

TEST_CASE("free_self_allocated frees the value of a strong") {
  using namespace loadable;
  using string = cista::raw::string;
  using plain = cista::strong<string, struct plain_>;

  auto p = plain{string{kLong, string::owning}};
  REQUIRE(p.v_.h_.self_allocated_);
  cista::free_self_allocated(&p);
  CHECK(!p.v_.h_.self_allocated_);

  // Not with a function of the user, which may have saved something that is not
  // a string: here it only looks like one that owns its memory.
  auto e = encoded{};
  std::memset(static_cast<void*>(&e), 0xFF, sizeof(e));
  auto const before = e.v_.h_.size_;
  cista::free_self_allocated(&e);
  CHECK(e.v_.h_.size_ == before);
  std::memset(static_cast<void*>(&e), 0, sizeof(e));
}

TEST_CASE("a strong with a serialize for an unknown target needs check_state") {
  using namespace loadable;
  using cista::mode;

  auto const save = [](auto const& value) {
    auto t = own_target{};
    cista::serialize(t, value);
    return std::move(t.buf_);
  };

  auto const known = save(own_checked{data::string{kLong}});
  auto b = known;
  CHECK_NOTHROW(cista::deserialize<own_checked>(b));
  CHECK(b == known);
  CHECK_NOTHROW(cista::deserialize<own_checked, mode::DEEP_CHECK>(b));
  CHECK(b == known);

  auto const known_auto = save(own_auto{data::string{kLong}});
  b = known_auto;
  CHECK_NOTHROW(cista::deserialize<own_auto, mode::DEEP_CHECK>(b));
  CHECK(b == known_auto);

  auto unknown = save(own{data::string{kLong}});
  CHECK_THROWS(cista::deserialize<own>(unknown));
}

TEST_CASE("check_state for a strong replaces the check of its value") {
  using namespace loadable;
  using cista::mode;

  auto const load = [](auto value, bool const corrupt) {
    using type = decltype(value);
    auto b = cista::serialize(value);
    if (corrupt) {
      reinterpret_cast<type*>(b.data())->v_.h_.size_ = 1U << 30U;
    }
    cista::deserialize<type, mode::DEEP_CHECK>(b);
  };

  CHECK_THROWS(load(validated{data::string{}}, false));
  CHECK_NOTHROW(load(validated{data::string{kLong}}, false));
  CHECK_THROWS(load(validated{data::string{kLong}}, true));

  CHECK_THROWS(load(replaced{data::string{}}, false));
  CHECK_NOTHROW(load(replaced{data::string{kLong}}, false));
  CHECK_NOTHROW(load(replaced{data::string{kLong}}, true));

  // With the recurse, the value is converted and freed, too.
  auto v = validated{data::string{kLong}};
  auto b = cista::serialize<mode::SERIALIZE_BIG_ENDIAN>(v);
  CHECK(cista::deserialize<validated, mode::SERIALIZE_BIG_ENDIAN>(b)->v_ ==
        kLong);
}
