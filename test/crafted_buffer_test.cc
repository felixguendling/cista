// Buffers in which two objects use the same memory. No writer produces them.
// Converting one object (its endianness or its raw pointers) changes the other
// one after its checks: DEEP_CHECK has to notice.

#include "doctest.h"

#include <cstdint>
#include <cstring>
#include <algorithm>
#include <exception>
#include <limits>
#include <memory>
#include <random>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/hashing.h"
#include "cista/serialization.h"
#endif

namespace data = cista::offset;

namespace crafted {

constexpr auto const BIG_ENDIAN_CHECKED =
    cista::mode::SERIALIZE_BIG_ENDIAN | cista::mode::DEEP_CHECK;

template <cista::mode Mode, typename T>
T get(cista::byte_buf const& buf, std::size_t const at) {
  auto x = T{};
  std::memcpy(&x, &buf[at], sizeof(x));
  return cista::convert_endian<Mode>(x);
}

template <cista::mode Mode, typename T>
void put(cista::byte_buf& buf, std::size_t const at, T x) {
  x = cista::convert_endian<Mode>(x);
  std::memcpy(&buf[at], &x, sizeof(x));
}

// The position that the serialized pointer at `at` points to.
template <cista::mode Mode>
std::size_t target_of(cista::byte_buf const& buf, std::size_t const at) {
  return at + static_cast<std::size_t>(get<Mode, cista::offset_t>(buf, at));
}

template <cista::mode Mode>
void point_to(cista::byte_buf& buf, std::size_t const at,
              std::size_t const target) {
  put<Mode>(
      buf, at,
      static_cast<cista::offset_t>(target) - static_cast<cista::offset_t>(at));
}

// Loads a copy without a byte to spare, so that a sanitizer sees every access
// outside of it.
template <typename T, cista::mode Mode>
void load(cista::byte_buf const& buf) {
  auto const copy =
      std::unique_ptr<std::uint8_t[]>{new std::uint8_t[buf.size()]};
  std::memcpy(copy.get(), buf.data(), buf.size());
  cista::deserialize<T, Mode>(copy.get(), copy.get() + buf.size());
}

// True if loading a copy leaves the memory behind it alone.
template <typename T, cista::mode Mode>
bool stays_inside(cista::byte_buf const& buf) {
  auto copy = buf;
  for (auto i = 0U; i != 256U; ++i) {
    copy.push_back(static_cast<std::uint8_t>(i));
  }
  auto const behind = cista::byte_buf(
      begin(copy) + static_cast<std::ptrdiff_t>(buf.size()), end(copy));
  try {
    cista::deserialize<T, Mode>(copy.data(), copy.data() + buf.size());
  } catch (std::exception const&) {
  }
  return std::equal(begin(behind), end(behind),
                    begin(copy) + static_cast<std::ptrdiff_t>(buf.size()));
}

struct numbers {
  data::vector<data::vector<std::uint32_t>> a_;
  data::vector<std::uint32_t> b_;
};

struct raw_pointers {
  cista::raw::vector<cista::raw::vector<std::uint32_t>> a_;
  cista::raw::vector<cista::raw::unique_ptr<std::int32_t>> b_;
};

struct entry {
  std::uint32_t key_;
  data::vector<std::uint32_t> v_;
};
struct hash_entry {
  std::size_t operator()(entry const& e) const {
    return static_cast<std::size_t>(cista::hashing<std::uint32_t>{}(e.key_));
  }
};
struct equal_entry {
  bool operator()(entry const& a, entry const& b) const {
    return a.key_ == b.key_;
  }
};
using table = data::hash_set<entry, hash_entry, equal_entry>;

struct leaf {
  std::uint32_t a_, b_;
};

struct pointers {
  data::vector<data::unique_ptr<leaf>> a_;
  data::unique_ptr<leaf> b_;
};

// Small buffers, so that two objects often collide.
template <typename A, typename B>
struct two {
  A a_;
  B b_;
};

constexpr auto const LONG_STRING = "a string that is too long for a short one";

template <typename T>
void fill(T& x) {
  using value_t = typename T::value_type;
  for (auto i = 0U; i != 3U; ++i) {
    if constexpr (std::is_arithmetic_v<value_t>) {
      x.emplace_back(static_cast<value_t>(1U));
    } else if constexpr (std::is_constructible_v<value_t, char const*>) {
      x.emplace_back(LONG_STRING);
    } else if constexpr (std::is_constructible_v<value_t, leaf*>) {
      x.emplace_back(new leaf{i, i});
    } else {
      x.emplace_back();
      x.back().resize(i + 1U);
    }
  }
}

template <typename String, template <typename> typename Ptr, typename GetKey,
          typename GetValue, typename Hash, typename Eq>
void fill(cista::hash_storage<cista::pair<std::uint32_t, String>, Ptr, GetKey,
                              GetValue, Hash, Eq>& x) {
  for (auto i = 0U; i != 3U; ++i) {
    x.emplace(i, LONG_STRING);
  }
}

void fill(table& x) {
  for (auto i = 0U; i != 3U; ++i) {
    auto e = entry{i, {}};
    e.v_.resize(2U);
    x.emplace(e);
  }
}

template <typename T>
void fill(cista::variant<std::uint32_t, T>& x) {
  auto v = T{};
  fill(v);
  x = std::move(v);
}

// Changes a few words (most of them into pointers to somewhere else in the
// buffer) or bytes.
template <cista::mode Mode>
void corrupt(cista::byte_buf& buf, std::mt19937_64& random) {
  constexpr auto const WORD = sizeof(cista::offset_t);
  auto const below = [&](std::size_t const n) {
    return static_cast<std::size_t>(random() % n);
  };
  auto const words = buf.size() / WORD;
  for (auto n = 1U + below(3U); n != 0U; --n) {
    auto const at = below(words) * WORD;
    auto const old = get<Mode, cista::offset_t>(buf, at);
    switch (below(5U)) {
      case 0U: point_to<Mode>(buf, at, below(words) * WORD); break;
      case 1U: {
        auto const step = static_cast<cista::offset_t>(below(33U) * WORD) -
                          static_cast<cista::offset_t>(16U * WORD);
        put<Mode>(
            buf, at,
            static_cast<cista::offset_t>(static_cast<std::uint64_t>(old) +
                                         static_cast<std::uint64_t>(step)));
        break;
      }
      case 2U:
        put<Mode>(buf, at, static_cast<cista::offset_t>(below(buf.size())));
        break;
      case 3U: std::memcpy(&buf[at], &buf[below(words) * WORD], WORD); break;
      default: buf[below(buf.size())] = static_cast<std::uint8_t>(random());
    }
  }
}

// Loads corrupted buffers, each one twice with other bytes around it. If
// loading and using the loaded object (saving it again) only touches the
// buffer, the result is the same both times, and the bytes around the buffer
// are still there.
template <typename T, cista::mode Mode>
void check_corrupted() {
  constexpr auto const AROUND = std::size_t{1024U};
  constexpr auto const RUNS = 3000U;

  auto x = T{};
  fill(x.a_);
  fill(x.b_);
  auto const buf = cista::serialize<Mode>(x);

  auto random = std::mt19937_64{42U};
  auto memory =
      std::vector<std::uint64_t>((buf.size() + 2U * AROUND) / 8U + 1U);
  auto* const all = reinterpret_cast<std::uint8_t*>(memory.data());
  auto* const from = all + AROUND;
  auto* const to = from + buf.size();

  auto accepted = 0U;
  auto wrong = 0U;
  for (auto run = 0U; run != RUNS; ++run) {
    auto input = buf;
    if (run != 0U) {
      corrupt<Mode>(input, random);
    }

    cista::byte_buf results[2];
    for (auto const second : {0U, 1U}) {
      auto const around = static_cast<std::uint8_t>(second == 0U ? 0U : 0x7FU);
      std::fill(all, from, around);
      std::copy(begin(input), end(input), from);
      std::fill(to, to + AROUND, around);

      T const* loaded = nullptr;
      try {
        loaded = cista::deserialize<T, Mode>(from, to);
      } catch (std::exception const&) {
      }
      if (loaded != nullptr) {
        results[second] = cista::serialize<cista::mode::ZERO_PADDING>(*loaded);
      }

      auto const is_unchanged = [&](std::uint8_t const b) {
        return b == around;
      };
      wrong += !std::all_of(all, from, is_unchanged) ||
               !std::all_of(to, to + AROUND, is_unchanged);
    }

    wrong += results[0] != results[1];
    accepted += !results[0].empty();
    if (run == 0U) {
      CHECK(accepted == 1U);
    }
  }
  CHECK(wrong == 0U);
  CHECK(accepted > RUNS / 10U);
  CHECK(accepted < RUNS);
}

template <typename A, typename B>
void check_corrupted_two() {
  constexpr auto const MODE =
      cista::mode::DEEP_CHECK | cista::mode::ZERO_PADDING;
  check_corrupted<two<A, B>, MODE>();
  check_corrupted<two<A, B>, MODE | cista::mode::SERIALIZE_BIG_ENDIAN>();
}

// The number of bits of a bitvec has the byte order of the buffer. In a derived
// class, it is copied with the object.
struct derived_bits : data::bitvec {};
struct with_bits {
  std::uint32_t before_;
  data::bitvec bits_;
  derived_bits derived_;
};

using bitvec_size_t = decltype(std::declval<data::bitvec>().size_);

// A copy of the buffer with n at a position, as it is in memory.
inline cista::byte_buf with_number(cista::byte_buf const& original,
                                   std::size_t const position,
                                   bitvec_size_t const n) {
  auto buf = original;
  std::memcpy(&buf[position], &n, sizeof(n));
  return buf;
}

template <cista::mode Mode>
void check_bitvec_size() {
  using size_type = bitvec_size_t;
  auto x = with_bits{};
  x.bits_.resize(100U);  // two blocks
  x.bits_.set(99U);
  x.derived_.resize(100U);
  x.derived_.set(64U);
  auto const original = cista::serialize<Mode>(x);
  {
    auto buf = original;
    auto const* l = cista::deserialize<with_bits, Mode>(buf);
    CHECK(l->bits_.size() == 100U);
    CHECK(l->bits_.test(99U));
    CHECK(!l->bits_.test(98U));
    CHECK(l->derived_.test(64U));
  }

  auto const at = [](data::bitvec const& member, with_bits const& object) {
    return static_cast<std::size_t>(
        reinterpret_cast<std::uint8_t const*>(&member.size_) -
        reinterpret_cast<std::uint8_t const*>(&object));
  };
  for (auto const is_derived : {false, true}) {
    auto const position = is_derived ? at(x.derived_, x) : at(x.bits_, x);
    auto const with_size = [&](size_type const n) {
      return with_number(original, position,
                         is_derived ? n : cista::convert_endian<Mode>(n));
    };
    // The number of blocks has to be the one that the bits need.
    CHECK_NOTHROW(load<with_bits, Mode>(with_size(128U)));
    CHECK_NOTHROW(load<with_bits, Mode>(with_size(65U)));
    CHECK_THROWS(load<with_bits, Mode>(with_size(64U)));
    CHECK_THROWS(load<with_bits, Mode>(with_size(1U)));
    CHECK_THROWS(load<with_bits, Mode>(with_size(0U)));
    // More: test(128) would read a third block.
    CHECK_THROWS(load<with_bits, Mode>(with_size(129U)));
    CHECK_THROWS(load<with_bits, Mode>(
        with_size(std::numeric_limits<size_type>::max())));
    CHECK(stays_inside<with_bits, Mode>(
        with_size(std::numeric_limits<size_type>::max())));
    CHECK_NOTHROW(load<with_bits, Mode | cista::mode::UNCHECKED>(
        with_size(std::numeric_limits<size_type>::max())));
  }
}

}  // namespace crafted

TEST_CASE("crafted buffer: a bitvec with more bits than its blocks hold") {
  crafted::check_bitvec_size<cista::mode::NONE>();
  crafted::check_bitvec_size<cista::mode::DEEP_CHECK>();
  crafted::check_bitvec_size<cista::mode::SERIALIZE_BIG_ENDIAN>();
  crafted::check_bitvec_size<crafted::BIG_ENDIAN_CHECKED>();
}

TEST_CASE("crafted buffer: converted numbers overwrite the size of a vector") {
  using namespace crafted;
  constexpr auto const MODE = BIG_ENDIAN_CHECKED;
  auto x = numbers{};
  x.a_.emplace_back();
  x.a_[0].resize(3U);
  x.b_.resize(2U);
  auto buf = cista::serialize<MODE>(x);
  CHECK_NOTHROW(load<numbers, MODE>(buf));

  auto const element = target_of<MODE>(buf, 0U);
  point_to<MODE>(buf, sizeof(x.a_), element + 8U);
  CHECK_THROWS(load<numbers, MODE>(buf));
}

TEST_CASE(
    "crafted buffer: a converted pointer overwrites the size of a vector") {
  using namespace crafted;
  constexpr auto const MODE = cista::mode::DEEP_CHECK;
  if constexpr (sizeof(void*) == 8U && sizeof(cista::offset_t) == 8U) {
    auto x = raw_pointers{};
    x.a_.emplace_back();
    x.b_.emplace_back(cista::raw::make_unique<std::int32_t>(1));
    auto buf = cista::serialize<MODE>(x);
    CHECK_NOTHROW(load<raw_pointers, MODE>(buf));

    // The size 0 is an offset of 0, which turns into an address.
    auto const element = target_of<MODE>(buf, 0U);
    point_to<MODE>(buf, sizeof(x.a_), element + 8U);
    CHECK_THROWS(load<raw_pointers, MODE>(buf));
  }
}

TEST_CASE("crafted buffer: converted numbers overwrite a unique_ptr") {
  using namespace crafted;
  constexpr auto const MODE = BIG_ENDIAN_CHECKED;
  auto x = pointers{};
  x.a_.emplace_back(data::make_unique<leaf>(leaf{1U, 2U}));
  x.b_ = data::make_unique<leaf>(leaf{3U, 4U});
  auto buf = cista::serialize<MODE>(x);
  CHECK_NOTHROW(load<pointers, MODE>(buf));

  // Converting the leaf of b_ changes the pointer in a_[0], which has already
  // been checked.
  auto const element = target_of<MODE>(buf, 0U);
  point_to<MODE>(buf,
                 static_cast<std::size_t>(cista_member_offset(pointers, b_)),
                 element);
  CHECK_THROWS(load<pointers, MODE>(buf));
}

TEST_CASE("crafted buffer: an entry overwrites the end of its hash table") {
  using namespace crafted;
  constexpr auto const MODE = BIG_ENDIAN_CHECKED;
  constexpr auto const EMPTY = static_cast<std::uint8_t>(table::EMPTY);
  constexpr auto const CAPACITY = std::size_t{15U};
  constexpr auto const LAST_WORD = std::size_t{12U};  // with the end marker
  auto const at_entries =
      static_cast<std::size_t>(cista_member_offset(table, entries_));
  auto const at_ctrl =
      static_cast<std::size_t>(cista_member_offset(table, ctrl_));
  auto const at_vector =
      static_cast<std::size_t>(cista_member_offset(entry, v_));

  auto buf = cista::byte_buf{};
  auto entries = std::size_t{0U};
  auto ctrl = std::size_t{0U};
  auto const is_empty = [&](std::size_t const i) {
    return buf[ctrl + i] == EMPTY;
  };

  // Keys that leave the last three slots empty.
  auto found = false;
  for (auto seed = 0U; seed != 1000U && !found; ++seed) {
    auto t = table{};
    for (auto i = 0U; i != 7U; ++i) {
      auto e = entry{seed * 7U + i, {}};
      e.v_.resize(1U);
      t.emplace(e);
    }
    buf = cista::serialize<MODE>(t);
    entries = target_of<MODE>(buf, at_entries);
    ctrl = target_of<MODE>(buf, at_ctrl);
    found = ctrl - entries == CAPACITY * sizeof(entry) && is_empty(12U) &&
            is_empty(13U) && is_empty(14U);
  }
  REQUIRE(found);
  CHECK_NOTHROW(load<table, MODE>(buf));

  // Swapping the bytes of the last word moves the end marker to slot 12 ...
  auto full = std::size_t{0U};
  while (is_empty(full)) {
    ++full;
  }
  point_to<MODE>(buf, entries + full * sizeof(entry) + at_vector,
                 ctrl + LAST_WORD);

  // ... whose entry is a valid one ...
  auto none = data::vector<std::uint32_t>{};
  auto const empty_vector = cista::serialize<MODE>(none);
  std::memcpy(&buf[entries + LAST_WORD * sizeof(entry) + at_vector],
              empty_vector.data(), sizeof(none));

  // ... and the next full slot is outside of the buffer.
  std::memset(&buf[ctrl + CAPACITY + 1U], EMPTY, table::WIDTH);
  auto const outside = (buf.size() - entries) / sizeof(entry) + 1U;
  REQUIRE(outside > CAPACITY);
  REQUIRE(outside <= CAPACITY + table::WIDTH);
  buf[ctrl + outside] = 0U;

  CHECK(stays_inside<table, MODE>(buf));
  CHECK_THROWS(load<table, MODE>(buf));
}

TEST_CASE("crafted buffer: loading corrupted buffers only uses the buffer") {
  using namespace crafted;
  using numbers_t = data::vector<std::uint32_t>;
  using pointers_t = data::vector<data::unique_ptr<leaf>>;
  check_corrupted_two<pointers_t, numbers_t>();
  check_corrupted_two<pointers_t, data::vector<data::string>>();
  check_corrupted_two<data::vector<data::vector<std::uint32_t>>, numbers_t>();
  check_corrupted_two<data::hash_map<std::uint32_t, data::string>, numbers_t>();
  check_corrupted_two<table, numbers_t>();
  check_corrupted_two<data::vector<std::uint8_t>, numbers_t>();
  check_corrupted_two<cista::variant<std::uint32_t, data::vector<data::string>>,
                      numbers_t>();

  if constexpr (sizeof(void*) == sizeof(cista::offset_t)) {
    namespace raw = cista::raw;
    using raw_pointers_t = raw::vector<raw::unique_ptr<leaf>>;
    check_corrupted_two<raw_pointers_t, raw::vector<raw::string>>();
    check_corrupted_two<raw::vector<raw::vector<std::uint32_t>>,
                        raw_pointers_t>();
    check_corrupted_two<raw::hash_map<std::uint32_t, raw::string>,
                        raw_pointers_t>();
  }
}

namespace crafted {

template <typename NumType>
using tree = data::rtree<std::uint64_t, 2U, NumType, 8U>;

template <typename NumType>
typename tree<NumType>::coord_t corner(unsigned const i) {
  return {static_cast<NumType>(i % 20U), static_cast<NumType>(i / 20U)};
}

constexpr auto const N_ENTRIES = 400U;

// Whole leaves lose their entries.
constexpr bool stays(unsigned const i) { return i < 80U || i >= 320U; }

template <typename NumType>
tree<NumType> tree_with_free_leaves() {
  auto t = tree<NumType>{};
  for (auto i = 0U; i != N_ENTRIES; ++i) {
    t.insert(corner<NumType>(i), corner<NumType>(i), std::uint64_t{i});
  }
  for (auto i = 0U; i != N_ENTRIES; ++i) {
    if (!stays(i)) {
      t.delete_element(corner<NumType>(i), corner<NumType>(i),
                       std::uint64_t{i});
    }
  }
  return t;
}

// Leaves of the free list with a link that is no possible number of entries.
template <typename Tree>
unsigned count_free_leaves(Tree const& t) {
  auto n = 0U;
  for (auto i = t.m_.free_list_;
       t.get_node(i).kind_ != Tree::kind::kEndFreeList;
       i = typename Tree::node_idx_t{t.get_node(i).count_}) {
    n += t.get_node(i).kind_ == Tree::kind::kLeaf && t.get_node(i).count_ > 8U;
  }
  return n;
}

template <typename NumType, cista::mode Mode>
void check_free_leaves() {
  using tree_t = tree<NumType>;
  auto t = tree_with_free_leaves<NumType>();
  REQUIRE(t.nodes_.size() > 8U);
  REQUIRE(count_free_leaves(t) != 0U);

  auto buf = cista::serialize<Mode>(t);
  CHECK_NOTHROW(load<tree_t, Mode>(buf));
  CHECK(stays_inside<tree_t, Mode>(buf));

  auto* const l = cista::deserialize<tree_t, Mode>(buf);
  CHECK(l->m_.free_list_ == t.m_.free_list_);
  CHECK(count_free_leaves(*l) == count_free_leaves(t));
  for (auto i = 0U; i != N_ENTRIES; ++i) {
    auto found = 0U;
    l->search(corner<NumType>(i), corner<NumType>(i),
              [&](auto const& min, auto const&, std::uint64_t const x) {
                found += x == i && min == corner<NumType>(i);
                return true;
              });
    CHECK(found == (stays(i) ? 1U : 0U));
  }
}

// (Not a local constant: MSVC does not accept one in a generic lambda.)
template <cista::mode Mode>
inline constexpr auto const unchecked_v = Mode | cista::mode::UNCHECKED;

template <cista::mode Mode>
void check_crafted_tree() {
  using tree_t = tree<float>;
  using node_t = typename tree_t::node;

  auto t = tree_with_free_leaves<float>();
  auto const original = cista::serialize<Mode>(t);
  CHECK_NOTHROW(load<tree_t, Mode>(original));

  auto const meta = static_cast<std::size_t>(cista_member_offset(tree_t, m_));
  using meta_t = typename tree_t::meta;
  auto const at_meta = [&](cista::offset_t const member) {
    return meta + static_cast<std::size_t>(member);
  };
  auto const at_root = at_meta(cista_member_offset(meta_t, root_));
  auto const at_free_list = at_meta(cista_member_offset(meta_t, free_list_));
  auto const at_count = at_meta(cista_member_offset(meta_t, count_));
  auto const at_height = at_meta(cista_member_offset(meta_t, height_));
  auto const nodes = target_of<Mode>(
      original, static_cast<std::size_t>(cista_member_offset(tree_t, nodes_)));
  auto const at_node = [&](std::uint32_t const i, cista::offset_t const off) {
    return nodes + i * sizeof(node_t) + static_cast<std::size_t>(off);
  };
  auto const node_count = [&](std::uint32_t const i) {
    return at_node(i, cista_member_offset(node_t, count_));
  };
  auto const node_kind = [&](std::uint32_t const i) {
    return at_node(i, cista_member_offset(node_t, kind_));
  };
  auto const child = [&](std::uint32_t const i, std::uint32_t const c) {
    return at_node(i, cista_member_offset(node_t, children_)) +
           c * sizeof(std::uint32_t);
  };

  auto const root = t.m_.root_.v_;
  auto const free = t.m_.free_list_.v_;
  auto const n_nodes = static_cast<std::uint32_t>(t.nodes_.size());
  auto const n_root = t.get_node(t.m_.root_).count_;
  auto leaf = t.m_.root_;
  while (t.get_node(leaf).kind_ == tree_t::kind::kBranch) {
    leaf = t.get_node(leaf).children_[0];
  }
  REQUIRE(leaf != t.m_.root_);
  REQUIRE(n_root > 1U);

  auto const rejects = [&](std::size_t const at, auto const x) {
    auto buf = original;
    put<Mode>(buf, at, x);
    CHECK_THROWS(load<tree_t, Mode>(buf));
    CHECK(stays_inside<tree_t, Mode>(buf));
    CHECK_NOTHROW(load<tree_t, unchecked_v<Mode>>(buf));
    CHECK(stays_inside<tree_t, unchecked_v<Mode>>(buf));
  };
  constexpr auto const MAX = std::numeric_limits<std::uint32_t>::max();

  SUBCASE("number of entries") {
    for (auto const n : {std::uint32_t{9U}, 1000U, MAX}) {
      rejects(node_count(leaf.v_), n);
      rejects(node_count(root), n);
    }
    rejects(node_count(root), std::uint32_t{0U});
    rejects(at_count, static_cast<std::uint32_t>(t.m_.count_ + 1U));
  }
  SUBCASE("kind") {
    for (auto const i : {root, leaf.v_, free}) {
      rejects(node_kind(i), std::uint8_t{3U});
      rejects(node_kind(i), std::uint8_t{0xFFU});
    }
    // Valid kinds, but not for these nodes.
    rejects(node_kind(root), std::uint8_t{0U});
    rejects(node_kind(leaf.v_), std::uint8_t{1U});
    rejects(node_kind(leaf.v_), std::uint8_t{2U});
  }
  SUBCASE("child index") {
    for (auto const i : {n_nodes, MAX}) {
      rejects(child(root, 0U), i);
      rejects(child(root, n_root - 1U), i);
    }
    rejects(child(root, 0U), root);  // endless recursion
    rejects(child(root, 0U), t.get_node(t.m_.root_).children_[1].v_);
    rejects(child(root, 0U), free);
  }
  SUBCASE("root") {
    for (auto const i : {n_nodes, MAX, free, leaf.v_}) {
      rejects(at_root, i);
    }
  }
  SUBCASE("height") {
    for (auto const h :
         {std::uint32_t{0U}, static_cast<std::uint32_t>(t.m_.height_ - 1U),
          static_cast<std::uint32_t>(t.m_.height_ + 1U), MAX}) {
      rejects(at_height, h);
    }
  }
  SUBCASE("free list") {
    for (auto const i : {n_nodes, MAX - 1U, root, leaf.v_}) {
      rejects(at_free_list, i);
    }
    for (auto const i : {n_nodes, MAX, root, leaf.v_, free}) {
      rejects(node_count(free), i);
    }
  }
}

// The checks of the tree hold for a type that inherits its members, too.
struct derived_tree : tree<float> {
  auto cista_members() { return std::tie(m_, nodes_); }
};

}  // namespace crafted

TEST_CASE("crafted buffer: rtree nodes in the free list link to each other") {
  using namespace crafted;
  check_free_leaves<float, cista::mode::NONE>();
  check_free_leaves<float, cista::mode::DEEP_CHECK>();
  check_free_leaves<float, cista::mode::ZERO_PADDING>();
  check_free_leaves<float, cista::mode::SERIALIZE_BIG_ENDIAN>();
  check_free_leaves<float, BIG_ENDIAN_CHECKED>();
  check_free_leaves<float, BIG_ENDIAN_CHECKED | cista::mode::ZERO_PADDING>();
  check_free_leaves<float, cista::mode::SERIALIZE_BIG_ENDIAN |
                               cista::mode::UNCHECKED>();
  check_free_leaves<std::int32_t, cista::mode::NONE>();
  check_free_leaves<std::int32_t, BIG_ENDIAN_CHECKED>();
}

TEST_CASE("crafted buffer: rtree") {
  crafted::check_crafted_tree<cista::mode::NONE>();
}

TEST_CASE("crafted buffer: rtree, DEEP_CHECK") {
  crafted::check_crafted_tree<cista::mode::DEEP_CHECK>();
}

TEST_CASE("crafted buffer: rtree, big endian") {
  crafted::check_crafted_tree<cista::mode::SERIALIZE_BIG_ENDIAN>();
}

TEST_CASE("crafted buffer: rtree, big endian and DEEP_CHECK") {
  crafted::check_crafted_tree<crafted::BIG_ENDIAN_CHECKED>();
}

TEST_CASE("crafted buffer: a type derived from an rtree") {
  using namespace crafted;
  auto t = derived_tree{};
  static_cast<tree<float>&>(t) = tree_with_free_leaves<float>();
  auto buf = cista::serialize(t);
  CHECK_NOTHROW(load<derived_tree, cista::mode::NONE>(buf));
  t.m_.root_ = derived_tree::node_idx_t{t.nodes_.size()};
  buf = cista::serialize(t);
  CHECK_THROWS(load<derived_tree, cista::mode::NONE>(buf));
}

TEST_CASE("crafted buffer: visiting an rtree node stays in its entries") {
  using tree_t = crafted::tree<float>;
  constexpr auto const MODE = cista::mode::NONE;
  auto t = tree_t{};
  for (auto i = 0U; i != 3U; ++i) {
    t.insert(crafted::corner<float>(i), crafted::corner<float>(i), i);
  }
  auto const c = cista::deserialization_context<MODE>{nullptr, nullptr};
  auto& n = t.get_node(t.m_.root_);
  auto const visits = [&]() {
    auto r = 0U;
    recurse(c, &n, [&](std::uint64_t*) { ++r; });
    return r;
  };
  CHECK(visits() == 3U);
  n.count_ = 8U;
  CHECK(visits() == 8U);
  n.count_ = 9U;  // the link of a node in the free list
  CHECK(visits() == 0U);
}
