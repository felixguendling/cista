#include "doctest.h"

#include <cstdint>
#include <cstring>
#include <new>
#include <tuple>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers.h"
#include "cista/serialization.h"
#include "cista/strong.h"
#endif

namespace data = cista::offset;

constexpr auto const kMode = cista::mode::ZERO_PADDING;

namespace zero_padding_test {

// 7 bytes padding after a_ and after c_.
struct plain {
  char a_{1};
  std::int64_t b_{2};
  char c_{3};
};

// Padding inside of a member (p_) and around a container that owns memory.
struct nested {
  std::int16_t x_{1};
  plain p_{};
  data::vector<std::int32_t> v_{};
  char y_{4};
};

struct base {
  auto cista_members() { return std::tie(l_, c_); }
  std::int64_t l_{7};
  char c_{5};
};

// Depending on the ABI, z_ and s_ are stored in the padding at the end of base.
struct derived : base {
  auto cista_members() { return std::tie(*static_cast<base*>(this), z_, s_); }
  char z_{9};
  cista::strong<std::uint8_t, struct s_tag> s_{11};
};

// Creates a T in memory that was filled with `fill` before, so that all bytes
// not written by the constructor or `init` have this value.
template <typename T, typename Init>
cista::byte_buf serialize_on(int const fill, Init&& init) {
  alignas(T) unsigned char mem[sizeof(T)];
  std::memset(mem, fill, sizeof(T));
  auto* el = new (mem) T;
  init(*el);
  auto buf = cista::serialize<kMode>(*el);
  el->~T();
  return buf;
}

// The same value has to give the same bytes, no matter what the unused bytes of
// the original contained.
template <typename T, typename Init>
cista::byte_buf check_same_bytes(Init&& init) {
  auto const a = serialize_on<T>(0xAA, init);
  auto const b = serialize_on<T>(0x55, init);
  CHECK(a == b);
  return a;
}

}  // namespace zero_padding_test

using namespace zero_padding_test;

TEST_CASE("zero padding: structs keep their values") {
  {
    auto buf = check_same_bytes<nested>([](nested& n) { n.v_.push_back(5); });
    auto const* n = cista::deserialize<nested, kMode>(buf);
    CHECK(n->x_ == 1);
    CHECK(n->p_.a_ == 1);
    CHECK(n->p_.b_ == 2);
    CHECK(n->p_.c_ == 3);
    REQUIRE(n->v_.size() == 1U);
    CHECK(n->v_[0] == 5);
    CHECK(n->y_ == 4);
  }

  {  // Zeroing the padding of base must not delete z_ and s_.
    auto buf = check_same_bytes<derived>([](derived&) {});
    auto const* d = cista::deserialize<derived, kMode>(buf);
    CHECK(d->l_ == 7);
    CHECK(d->c_ == 5);
    CHECK(d->z_ == 9);
    CHECK(d->s_.v_ == 11U);
  }
}

TEST_CASE("zero padding: gaps between objects in a reused buffer") {
  // 3 characters, followed by a gap of 5 bytes, because b_ has to start at a
  // multiple of 8.
  struct gap {
    data::vector<char> a_;
    data::vector<std::int64_t> b_;
  };
  auto g = gap{};
  g.a_.resize(3U, 'a');
  g.b_.resize(2U, 1);

  // Fill the buffer with 0xFF: cista::buffer keeps old bytes when it is reused.
  auto buf = cista::buf<cista::buffer>{};
  buf.buf_.resize(1024U);
  std::memset(buf.base(), 0xFF, buf.size());
  buf.reset();
  cista::serialize<kMode>(buf, g);

  // The default buffer (std::vector) sets new bytes to zero.
  auto const expected = cista::serialize<kMode>(g);
  REQUIRE(buf.size() == expected.size());
  CHECK(std::memcmp(buf.base(), expected.data(), expected.size()) == 0);
}

TEST_CASE("zero padding: containers") {
  using tuple_t = cista::tuple<char, std::int64_t, char>;
  using optional_t = cista::optional<std::int64_t>;
  using variant_t = cista::variant<char, std::int64_t>;

  check_same_bytes<data::pair<char, std::int64_t>>([](auto& p) {
    p.first = 1;
    p.second = 2;
  });
  check_same_bytes<tuple_t>([](tuple_t& t) { t = tuple_t{'a', 2, 'b'}; });
  check_same_bytes<data::vector<plain>>([](auto& v) { v.resize(3U); });

  // The storage of an empty optional is not initialized.
  check_same_bytes<optional_t>([](optional_t&) {});
  check_same_bytes<optional_t>([](optional_t& o) { o = std::int64_t{5}; });

  // The active alternative (1 byte) does not fill the storage (8 bytes).
  auto variant_buf =
      check_same_bytes<variant_t>([](variant_t& v) { v = char{1}; });
  auto const* v = cista::deserialize<variant_t, kMode>(variant_buf);
  REQUIRE(v->index() == 0U);
  CHECK(cista::get<char>(*v) == 1);

  // Slots without an entry are not initialized.
  using map_t = data::hash_map<std::int32_t, plain>;
  auto map_buf = check_same_bytes<map_t>([](map_t& m) {
    for (auto i = 0; i != 5; ++i) {
      m[i].b_ = i;
    }
  });
  auto const* m = cista::deserialize<map_t, kMode>(map_buf);
  REQUIRE(m->size() == 5U);
  for (auto i = 0; i != 5; ++i) {
    CHECK(m->at(i).b_ == i);
  }

  // cista_members() of bitvec does not list the size: it has to be kept.
  auto bitvec_buf = check_same_bytes<data::bitvec>([](data::bitvec& b) {
    b.resize(100U);
    b.set(99U, true);
  });
  auto const* b = cista::deserialize<data::bitvec, kMode>(bitvec_buf);
  CHECK(b->size() == 100U);
  CHECK(b->test(99U));
  CHECK(b->count() == 1U);
}
