#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers.h"
#include "cista/containers/flat_matrix.h"
#include "cista/serialization.h"
#endif

// Buffers from untrusted sources: every test serializes a valid value and
// changes single fields of the buffer. Reading the result would access memory
// outside of the buffer (or never end), so deserialize has to reject it.
namespace untrusted_buffer_test {

namespace data = cista::offset;
using cista::mode;

template <typename T>
T* root(cista::byte_buf& buf) {
  return reinterpret_cast<T*>(buf.data());
}

// The checks don't depend on DEEP_CHECK.
template <typename T>
void check_rejected(cista::byte_buf const& buf) {
  auto simple = buf;
  CHECK_THROWS((cista::deserialize<T>(simple)));
  auto deep = buf;
  CHECK_THROWS((cista::deserialize<T, mode::DEEP_CHECK>(deep)));
}

// The same value is still accepted if nothing was changed.
template <typename T>
cista::byte_buf serialize_valid(T& value) {
  auto const buf = cista::serialize(value);
  auto simple = buf;
  CHECK_NOTHROW((cista::deserialize<T>(simple)));
  auto deep = buf;
  CHECK_NOTHROW((cista::deserialize<T, mode::DEEP_CHECK>(deep)));
  return buf;
}

using map_t = data::hash_map<std::uint32_t, data::string>;

inline map_t make_map(std::uint32_t const n_entries) {
  auto m = map_t{};
  for (auto i = 0U; i != n_entries; ++i) {
    m.emplace(i, data::string{"longer than the short string optimization"});
  }
  return m;
}

// The control bytes of the first slots are repeated after the end of the table.
// A copy that says "full" for an empty slot lets find() return this slot, but
// its content (here: a string with any size) was never checked.
TEST_CASE("untrusted: hash map with different cloned control bytes") {
  auto m = make_map(5U);
  auto buf = serialize_valid(m);
  auto* r = root<map_t>(buf);
  REQUIRE(r->capacity_ == 7U);
  for (auto i = 0U; i != map_t::WIDTH; ++i) {
    auto changed = buf;
    auto* c = root<map_t>(changed);
    auto& clone = c->ctrl_[c->capacity_ + 1U + i];
    clone = map_t::is_empty(clone) ? static_cast<map_t::ctrl_t>(1)
                                   : map_t::ctrl_t::EMPTY;
    check_rejected<map_t>(changed);
  }
}

// find() stops at the first empty slot. The table has 3 slots, all of them are
// full. Only the control bytes after the table are empty. Without them, find()
// for a missing key would never end.
TEST_CASE("untrusted: hash map without an empty slot") {
  auto m = make_map(3U);
  auto buf = serialize_valid(m);
  auto* r = root<map_t>(buf);
  REQUIRE(r->capacity_ == 3U);
  for (auto i = 0U; i != map_t::WIDTH; ++i) {
    r->ctrl_[r->capacity_ + 1U + i] = static_cast<map_t::ctrl_t>(1);
  }
  check_rejected<map_t>(buf);
}

// The same for the empty map: its control bytes are part of the buffer.
TEST_CASE("untrusted: empty hash map without empty control bytes") {
  auto m = map_t{};
  auto buf = serialize_valid(m);
  auto* r = root<map_t>(buf);
  REQUIRE(r->capacity_ == 0U);
  for (auto i = 0U; i != map_t::WIDTH; ++i) {
    r->ctrl_[1U + i] = map_t::ctrl_t::DELETED;
  }
  check_rejected<map_t>(buf);
}

// Slots are computed with "hash & capacity", which only works for 2^n - 1.
// The map has 7 slots, the first one is cut off: 6 slots with matching sizes
// and control bytes remain.
TEST_CASE("untrusted: hash set capacity is not 2^n-1") {
  using set_t = data::hash_set<std::uint64_t>;
  auto s = set_t{};
  for (auto i = 0U; i != 5U; ++i) {
    s.emplace(i);
  }
  auto buf = serialize_valid(s);
  auto* r = root<set_t>(buf);
  REQUIRE(r->capacity_ == 7U);
  r->entries_ = r->entries_.get() + 1;
  auto* ctrl = r->ctrl_.get();
  r->size_ -= set_t::is_full(ctrl[0]) ? 1U : 0U;
  r->capacity_ = 6U;
  r->growth_left_ = 0U;
  std::memmove(ctrl, ctrl + 1, 7U);
  std::memcpy(ctrl + 7, ctrl, 6U);
  std::memset(ctrl + 13, set_t::ctrl_t::EMPTY, 2U);
  check_rejected<set_t>(buf);
}

struct tree {
  data::vector<tree> children_;
};

struct list {
  std::uint32_t value_{0U};
  data::unique_ptr<list> next_;
};

struct hash_tree {
  data::hash_map<std::uint32_t, data::vector<hash_tree>> children_;
};

// The value owns itself: following it would never end and use up the stack.
TEST_CASE("untrusted: types that contain themselves") {
  SUBCASE("vector") {
    auto t = tree{};
    t.children_.emplace_back();
    auto buf = serialize_valid(t);
    root<tree>(buf)->children_.el_ = root<tree>(buf);
    check_rejected<tree>(buf);
  }

  SUBCASE("unique_ptr") {
    auto l = list{};
    l.next_ = data::make_unique<list>();
    auto buf = serialize_valid(l);
    root<list>(buf)->next_.el_ = root<list>(buf);
    check_rejected<list>(buf);
  }

  SUBCASE("hash map") {
    auto t = hash_tree{};
    t.children_.emplace(1U, data::vector<hash_tree>{});
    t.children_.at(1U).emplace_back();
    auto buf = serialize_valid(t);
    auto* r = root<hash_tree>(buf);
    r->children_.begin()->second.el_ = r;
    check_rejected<hash_tree>(buf);
  }
}

// 40 levels with two elements each, and both elements of a level have the same
// children. The buffer has less than 4 kB but following all paths needs 2^40
// steps.
TEST_CASE("untrusted: shared children") {
  constexpr auto const kLevels = 40U;
  auto buf = cista::byte_buf((1U + 2U * kLevels) * sizeof(tree));
  auto* t = reinterpret_cast<tree*>(buf.data());
  for (auto i = 0U; i != 1U + 2U * kLevels; ++i) {
    new (t + i) tree{};
  }
  for (auto i = 0U; i != 1U + 2U * (kLevels - 1U); ++i) {
    t[i].children_.el_ = t + 1U + 2U * ((i + 1U) / 2U);
    t[i].children_.used_size_ = 2U;
    t[i].children_.allocated_size_ = 2U;
  }
  check_rejected<tree>(buf);
}

// A long chain is valid. It must not use up the stack: neither if the elements
// own each other (list) nor if they only point to each other (node).
TEST_CASE("untrusted: long chains are accepted") {
  constexpr auto const kLength = 200'000U;

  SUBCASE("unique_ptr") {
    auto buf = cista::byte_buf(kLength * sizeof(list));
    auto* l = reinterpret_cast<list*>(buf.data());
    for (auto i = 0U; i != kLength; ++i) {
      new (l + i) list{};
      l[i].value_ = i;
    }
    for (auto i = 0U; i != kLength - 1U; ++i) {
      l[i].next_.el_ = l + i + 1U;
    }

    auto length = 0U;
    for (list const* x = cista::deserialize<list, mode::DEEP_CHECK>(buf);
         x != nullptr; x = x->next_.get()) {
      length += (x->value_ == length) ? 1U : 0U;
    }
    CHECK(length == kLength);
  }

  SUBCASE("ptr") {
    struct node {
      data::ptr<node> next_{nullptr};
    };
    auto v = data::vector<node>{};
    v.resize(kLength);
    auto buf = cista::serialize(v);
    auto* r = root<data::vector<node>>(buf);
    for (auto i = 0U; i != kLength - 1U; ++i) {
      (*r)[i].next_ = &(*r)[i + 1U];
    }

    auto length = 0U;
    auto const* x =
        cista::deserialize<data::vector<node>, mode::DEEP_CHECK>(buf);
    for (node const* n = &(*x)[0]; n != nullptr; n = n->next_.get()) {
      ++length;
    }
    CHECK(length == kLength);
  }
}

// DEEP_CHECK follows pointers. The pointer refers to numbers that look like a
// string with 1,000,000 characters.
TEST_CASE("untrusted: pointer to something that is not a string") {
  struct serialize_me {
    data::vector<std::uint64_t> numbers_;
    data::ptr<data::string> s_{nullptr};
  } x;
  x.numbers_.resize(sizeof(data::string) / sizeof(std::uint64_t) + 1U);
  auto buf = serialize_valid(x);
  auto* r = root<serialize_me>(buf);
  auto* s = reinterpret_cast<data::string*>(r->numbers_.data());
  s->h_.is_short_ = false;
  s->h_.ptr_ = reinterpret_cast<char const*>(buf.data());
  s->h_.size_ = 1'000'000U;
  r->s_ = s;
  CHECK_THROWS((cista::deserialize<serialize_me, mode::DEEP_CHECK>(buf)));
}

// Many pointers to the same object: this is valid, the object owns its memory
// only once.
TEST_CASE("untrusted: many pointers to one object are accepted") {
  struct serialize_me {
    data::unique_ptr<data::indexed_vector<data::string>> object_;
    data::vector<data::ptr<data::indexed_vector<data::string>>> ptrs_;
    data::vector<data::ptr<data::string>> strings_;
  } x;
  x.object_ = data::make_unique<data::indexed_vector<data::string>>();
  x.object_->emplace_back("longer than the short string optimization");
  for (auto i = 0U; i != 100U; ++i) {
    x.ptrs_.emplace_back(x.object_.get());
    x.strings_.emplace_back(&x.object_->front());
  }
  auto buf = serialize_valid(x);
  auto const* r = cista::deserialize<serialize_me, mode::DEEP_CHECK>(buf);
  CHECK(r->ptrs_.back()->front() == x.object_->front());
  CHECK(*r->strings_.back() == x.object_->front());
}

// Short strings store the number of free characters (15 - length). 100 would
// result in a length of 15 - 100. The second case has no terminating zero.
TEST_CASE("untrusted: short cstring") {
  auto s = data::cstring{"abc"};
  auto buf = serialize_valid(s);

  SUBCASE("length") { root<data::cstring>(buf)->s_.remaining_ = 100; }
  SUBCASE("terminator") {
    std::memset(buf.data(), 'x', data::cstring::short_length_limit);
  }

  check_rejected<data::cstring>(buf);
}

// A bool is one byte, only 0 and 1 are valid. Code like "array[b]" would read
// outside of an array with two elements for the value 200.
TEST_CASE("untrusted: bool is neither 0 nor 1") {
  SUBCASE("field") {
    struct serialize_me {
      std::uint32_t x_{1U};
      bool b_{true};
    } x;
    auto buf = serialize_valid(x);
    std::memset(&root<serialize_me>(buf)->b_, 200, 1U);
    check_rejected<serialize_me>(buf);
  }

  SUBCASE("vector") {
    auto v = data::vector<bool>{};
    v.emplace_back(false);
    v.emplace_back(true);
    auto buf = serialize_valid(v);
    std::memset(root<data::vector<bool>>(buf)->data() + 1, 200, 1U);
    check_rejected<data::vector<bool>>(buf);
  }
}

// Raw pointers are stored as offsets, deserialize replaces them. Here, the
// vector of pointers b_ refers to the size of the vector a_, which was checked
// before: replacing the "pointer" writes an address into the size.
#ifndef CISTA_TEST_NO_RAW_SERIALIZATION
TEST_CASE("untrusted: raw pointer overwrites a checked size") {
  struct serialize_me {
    cista::basic_vector<std::uint8_t, cista::raw::ptr, false, std::uintptr_t>
        a_;
    cista::raw::vector<cista::raw::ptr<std::uint8_t>> b_;
    cista::raw::vector<std::uint64_t> unused_;
  } x;
  x.a_.resize(8U);
  x.b_.emplace_back(nullptr);
  x.unused_.resize(16U);
  auto buf = cista::serialize(x);
  auto* r = root<serialize_me>(buf);
  r->b_.el_ = reinterpret_cast<cista::raw::ptr<std::uint8_t>*>(
      reinterpret_cast<std::uint8_t*>(&r->a_.used_size_) -
      reinterpret_cast<std::uint8_t*>(&r->b_.el_));
  CHECK_THROWS((cista::deserialize<serialize_me>(buf)));
}
#endif

// Data nested deeper than 32 levels is loaded later, after its size and pointer
// were already checked. Here, the last element of a chain with 40 elements
// contains numbers (or raw pointers) that refer to exactly this size or pointer
// of an element that is still waiting: loading them changes what was checked
// before. The waiting element would then access memory far outside of the
// buffer, so it has to be checked again.
template <typename Link>
struct chain_link {
  Link link_;
  data::unique_ptr<chain_link> next_;
};

// Creates the chain, `init` fills each element, `attack` gets a pointer to the
// element at depth `i` and to the last element in the serialized buffer. The
// positions are the same in a copy of the buffer that was already loaded.
template <typename Link, mode Mode, typename Init, typename Attack>
void check_changed_after_check(Init&& init, Attack&& attack) {
  using link_t = chain_link<Link>;
  constexpr auto const kLength = 40U;

  auto root = link_t{};
  auto* last = &root;
  init(last->link_);
  for (auto i = 1U; i != kLength; ++i) {
    last->next_ = data::make_unique<link_t>();
    last = last->next_.get();
    init(last->link_);
  }
  auto const buf = cista::serialize<Mode>(root);

  auto loaded = buf;
  auto positions = std::vector<std::ptrdiff_t>{};
  for (auto const* x = cista::deserialize<link_t, Mode>(loaded); x != nullptr;
       x = x->next_.get()) {
    positions.emplace_back(reinterpret_cast<std::uint8_t const*>(x) -
                           loaded.data());
  }
  REQUIRE(positions.size() == kLength);

  // It depends on the types which element is the first one that has to wait.
  for (auto i = 25U; i != kLength - 1U; ++i) {
    auto changed = buf;
    attack(reinterpret_cast<link_t*>(changed.data() + positions[i])->link_,
           reinterpret_cast<link_t*>(changed.data() + positions.back())->link_);
    CHECK_THROWS((cista::deserialize<link_t, Mode>(changed)));
  }
}

TEST_CASE("untrusted: change after check, big endian") {
  static constexpr auto const kMode = mode::SERIALIZE_BIG_ENDIAN;

  struct link {
    data::vector<std::uint32_t> numbers_;
    data::unique_ptr<std::uint64_t> number_;
    data::hash_map<std::uint32_t, std::uint32_t> map_;
  };
  auto const init = [](link& l) {
    l.numbers_.resize(2U);
    l.number_ = data::make_unique<std::uint64_t>(7U);
    l.map_.emplace(1U, 2U);
  };

  // Lets the numbers of the last element start at `target`.
  auto const refer_to = [](link& last, void const* target) {
    auto const offset =
        reinterpret_cast<std::uint8_t const*>(target) -
        reinterpret_cast<std::uint8_t const*>(&last.numbers_.el_);
    last.numbers_.el_.offset_ =
        cista::convert_endian<kMode>(static_cast<cista::offset_t>(offset));
  };

  SUBCASE("vector size") {
    check_changed_after_check<link, kMode>(init, [&](link& l, link& last) {
      refer_to(last, &l.numbers_.used_size_);
    });
  }

  SUBCASE("unique_ptr") {
    check_changed_after_check<link, kMode>(
        init, [&](link& l, link& last) { refer_to(last, &l.number_.el_); });
  }

  SUBCASE("hash map capacity") {
    check_changed_after_check<link, kMode>(
        init, [&](link& l, link& last) { refer_to(last, &l.map_.capacity_); });
  }
}

// Containers that store indices or sizes of another member: the changed index
// is 1,000,000 or not sorted.
TEST_CASE("untrusted: vecvec") {
  using vecvec = data::vecvec<std::uint32_t, std::uint32_t>;
  auto v = vecvec{};
  v.emplace_back({1U, 2U});
  v.emplace_back({3U});
  auto buf = serialize_valid(v);
  auto& starts = root<vecvec>(buf)->bucket_starts_;
  REQUIRE(starts == data::vector<std::uint32_t>{0U, 2U, 3U});

  SUBCASE("end of the last bucket") { starts[2] = 1'000'000U; }
  SUBCASE("one too many") { starts[2] = 4U; }
  SUBCASE("start > end") { starts[1] = 1'000'000U; }

  check_rejected<vecvec>(buf);
}

TEST_CASE("untrusted: nvec") {
  using nvec = data::nvec<std::uint32_t, std::uint32_t, 2>;
  auto v = nvec{};
  v.emplace_back(std::vector<std::vector<std::uint32_t>>{{1U, 2U}, {3U}});
  auto buf = serialize_valid(v);
  auto& index = root<nvec>(buf)->index_;
  REQUIRE(index[0] == data::vector<std::uint32_t>{0U, 2U, 3U});
  REQUIRE(index[1] == data::vector<std::uint32_t>{0U, 2U});

  SUBCASE("data index") { index[0][2] = 4U; }
  SUBCASE("bucket index") { index[1][1] = 3U; }
  SUBCASE("start > end") { index[0][1] = 1'000'000U; }

  check_rejected<nvec>(buf);
}

TEST_CASE("untrusted: fws_multimap") {
  using multimap = data::fws_multimap<std::uint32_t, std::uint32_t>;
  auto m = multimap{};
  m.push_back(1U);
  m.push_back(2U);
  m.finish_key();
  m.finish_map();
  auto buf = serialize_valid(m);
  auto& index = root<multimap>(buf)->index_;
  REQUIRE(index == data::vector<std::uint32_t>{0U, 2U});

  SUBCASE("end") { index[1] = 3U; }
  SUBCASE("start > end") { index[0] = 1'000'000U; }

  check_rejected<multimap>(buf);
}

TEST_CASE("untrusted: mutable_fws_multimap") {
  using multimap = data::mutable_fws_multimap<std::uint32_t, std::uint32_t>;
  auto m = multimap{};
  m[0U].push_back(1U);
  auto buf = serialize_valid(m);
  auto& bucket = root<multimap>(buf)->index_[0U];

  SUBCASE("size") { bucket.size_ = 1'000'000U; }
  SUBCASE("begin") { bucket.begin_ = 1'000'000U; }
  SUBCASE("begin + size overflow") { bucket.begin_ = 0xFFFF'FFFFU; }

  check_rejected<multimap>(buf);
}

TEST_CASE("untrusted: paged_vecvec") {
  using paged_vecvec = cista::paged_vecvec<
      data::vector<cista::page<std::uint32_t, std::uint32_t>>,
      cista::paged<data::vector<std::uint32_t>, std::uint32_t, std::uint32_t>,
      std::uint32_t>;
  auto v = paged_vecvec{};
  v.emplace_back(std::vector<std::uint32_t>{1U, 2U});
  auto buf = serialize_valid(v);
  auto& page = root<paged_vecvec>(buf)->idx_[0U];

  SUBCASE("size") { page.size_ = 1'000'000U; }
  SUBCASE("start") { page.start_ = 1'000'000U; }
  SUBCASE("start + size overflow") { page.start_ = 0xFFFF'FFFFU; }

  check_rejected<paged_vecvec>(buf);
}

// 64 bits need exactly one block.
TEST_CASE("untrusted: bitvec") {
  auto v = data::bitvec{};
  v.resize(64U);
  auto buf = serialize_valid(v);

  SUBCASE("too many bits") { root<data::bitvec>(buf)->size_ = 65U; }
  SUBCASE("too many blocks") { root<data::bitvec>(buf)->size_ = 0U; }

  check_rejected<data::bitvec>(buf);
}

// Bucket 0 is the default value, buckets 1 and 2 are stored: the key frame of
// the first 512 buckets is 1.
TEST_CASE("untrusted: sparse_vecvec") {
  using sparse_vecvec = data::sparse_vecvec<std::uint32_t, std::uint32_t>;
  auto v = sparse_vecvec::with_default({7U});
  v.emplace_back({7U});
  v.emplace_back({1U, 2U});
  v.emplace_back({3U});
  auto buf = serialize_valid(v);
  auto* r = root<sparse_vecvec>(buf);
  REQUIRE(r->key_frames_ == data::vector<std::uint32_t>{1U});

  SUBCASE("key frame") { r->key_frames_[0] = 1'000'000U; }
  SUBCASE("more bits than buckets") { r->has_bucket_.set(0U); }
  SUBCASE("no key frame") {
    r->key_frames_.el_ = nullptr;
    r->key_frames_.used_size_ = 0U;
    r->key_frames_.allocated_size_ = 0U;
  }

  check_rejected<sparse_vecvec>(buf);
}

// The single header does not contain flat_matrix.
#ifndef SINGLE_HEADER
TEST_CASE("untrusted: flat_matrix") {
  using matrix = data::flat_matrix<std::uint32_t>;
  auto m = data::make_flat_matrix<std::uint32_t>(2U, 3U);
  auto buf = serialize_valid(m);
  auto* r = root<matrix>(buf);

  SUBCASE("rows") { r->n_rows_ = 3U; }
  SUBCASE("columns") { r->n_columns_ = 1'000'000U; }
  SUBCASE("rows * columns overflow") {
    r->n_rows_ = 0x1'0000U;
    r->n_columns_ = 0x1'0000U;
  }

  check_rejected<matrix>(buf);
}
#endif

// 100 entries, up to 64 per node: the root is a branch with several leaves.
TEST_CASE("untrusted: rtree") {
  using rtree = data::rtree<std::uint32_t>;
  auto t = rtree{};
  for (auto i = 0U; i != 100U; ++i) {
    auto const x = static_cast<float>(i);
    t.insert({x, x}, {x, x}, i);
  }
  auto buf = serialize_valid(t);
  auto* r = root<rtree>(buf);
  auto& n = r->nodes_[r->m_.root_];
  REQUIRE(n.kind_ == rtree::kind::kBranch);
  REQUIRE(n.count_ >= 2U);

  SUBCASE("root") { r->m_.root_ = rtree::node_idx_t{1'000'000U}; }
  SUBCASE("child") { n.children_[1] = rtree::node_idx_t{1'000'000U}; }
  SUBCASE("child is the parent") { n.children_[1] = r->m_.root_; }
  SUBCASE("count") { n.count_ = 65U; }
  SUBCASE("kind") { n.kind_ = static_cast<rtree::kind>(100U); }

  check_rejected<rtree>(buf);
}

// For example an empty file or network message. There is no first element. So
// accessing it to get the address of the data would abort the program if the
// standard library checks the index.
TEST_CASE("untrusted: empty input") {
  struct message {
    data::vector<int> numbers_;
  };
  constexpr auto const kChecks =
      mode::WITH_STATIC_VERSION | mode::WITH_INTEGRITY;

  auto bytes = cista::byte_buf{};
  check_rejected<message>(bytes);
  CHECK_THROWS((cista::deserialize<message, kChecks>(bytes)));
  CHECK_THROWS(cista::unchecked_deserialize<message>(bytes));

  auto str = std::string{};
  CHECK_THROWS(cista::deserialize<message>(str));
  CHECK_THROWS(cista::deserialize<message>(std::string_view{}));

  auto buf = cista::buffer{std::size_t{0U}};
  CHECK_THROWS(cista::deserialize<message>(buf));

  // A valid message can be loaded from a string_view.
  auto const value = message{{1, 2, 3}};
  auto const valid = cista::serialize(value);
  CHECK(cista::deserialize<message>(
            std::string_view{reinterpret_cast<char const*>(valid.data()),
                             valid.size()})
            ->numbers_ == data::vector<int>{1, 2, 3});
}

// The version is complete, but the last byte of the value is missing. This is
// an error even if all other checks are disabled.
TEST_CASE("untrusted: input ends in the middle of the value") {
  struct message {
    int a_, b_;
  };
  constexpr auto const kVersion = mode::WITH_STATIC_VERSION;

  auto const value = message{1, 2};
  auto buf = cista::serialize<kVersion>(value);
  CHECK(cista::unchecked_deserialize<message, kVersion>(buf)->b_ == 2);

  buf.pop_back();
  CHECK_THROWS((cista::unchecked_deserialize<message, kVersion>(buf)));
  CHECK_THROWS((cista::unchecked_deserialize<message, kVersion>(
      buf.data(), buf.data() + buf.size())));
  CHECK_THROWS((cista::deserialize<message, kVersion>(buf)));
}

}  // namespace untrusted_buffer_test
