#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <array>
#include <filesystem>
#include <limits>
#include <list>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/mmap_vec.h"
#include "cista/containers/mutable_fws_multimap.h"
#include "cista/containers/paged.h"
#include "cista/containers/paged_vecvec.h"
#include "cista/containers/vecvec.h"
#include "cista/strong.h"
#endif

TEST_CASE("vecvec insert begin test") {
  using key = cista::strong<unsigned, struct x_>;
  struct value {
    double lat_, lng_;
  };
  using data = cista::raw::vecvec<key, value>;

  data d;
  CHECK(d.size() == 0U);
  CHECK(d.empty());

  d.emplace_back(
      std::initializer_list<value>{value{1.0, 1.0}, value{2.0, 2.0}});
  CHECK(d.size() == 1);
  CHECK(d[key{0}].size() == 2);
}

TEST_CASE("vecvec string test") {
  using key = cista::strong<unsigned, struct x_>;
  using data = cista::raw::vecvec<key, char>;

  data d;
  d.emplace_back("hello");
  CHECK(d[key{0U}].view() == "hello");
}

TEST_CASE("vecvec sort bucket test") {
  using key = cista::strong<unsigned, struct x_>;
  using data = cista::raw::vecvec<key, char>;

  data d;
  d.emplace_back("hello");

  std::sort(begin(d.at(key{0})), end(d.at(key{0})));

  CHECK_EQ("ehllo", d.at(key{0}).view());
}

TEST_CASE("vecvec bucket emplace_back test") {
  using key = cista::strong<unsigned, struct x_>;
  using data = cista::raw::vecvec<key, char>;

  data d;
  d.emplace_back("hello");
  d.emplace_back("world");
  d.emplace_back("test");

  d[key{0}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("world", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{1}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("worldx", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{2}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("worldx", d[key{1}].view());
  CHECK_EQ("testx", d[key{2}].view());
}

TEST_CASE("vecvec bucket grow test") {
  using key = cista::strong<unsigned, struct x_>;
  using data = cista::raw::vecvec<key, char>;
  using std::literals::operator""sv;

  data d;
  d.emplace_back("hello");
  d.emplace_back("world");

  {
    d[key{0}].grow(10);

    CHECK_EQ("hello\0\0\0\0\0"sv, d[key{0}].view());
    CHECK_EQ("world", d[key{1}].view());
  }
  {
    d[key{0}].grow(13, ' ');

    CHECK_EQ("hello\0\0\0\0\0   "sv, d[key{0}].view());
    CHECK_EQ("world", d[key{1}].view());
  }
  {
    CHECK_THROWS_AS(d[key{0}].grow(5), std::runtime_error);
  }
}

TEST_CASE("vecvec resize test") {
  using key = cista::strong<unsigned, struct x_>;
  using data = cista::raw::vecvec<key, char>;

  data d;
  d.emplace_back("hello");
  d.emplace_back("world");
  d.emplace_back("test");

  d.resize(5);

  auto const expected = std::array<std::string_view, 5>{
      std::string_view{"hello"}, std::string_view{"world"},
      std::string_view{"test"}, std::string_view{""}, std::string_view{""}};
  for (auto i = 0U; i != d.size(); ++i) {
    CHECK((d[key{i}].view() == expected[i]));
  }

  d.resize(1);
  auto const expected_1 =
      std::array<std::string_view, 1>{std::string_view{"hello"}};
  for (auto i = 0U; i != d.size(); ++i) {
    CHECK((d[key{i}].view() == expected_1[i]));
  }
}

TEST_CASE("vecvec mmap") {
  using key = cista::strong<unsigned, struct x_>;
  using idx_t = cista::mmap_vec<cista::base_t<key>>;
  using data_t = cista::mmap_vec<char>;

  auto idx = idx_t{cista::mmap{std::tmpnam(nullptr)}};
  auto data = data_t{cista::mmap{std::tmpnam(nullptr)}};
  auto d =
      cista::basic_vecvec<key, data_t, idx_t>{std::move(data), std::move(idx)};

  d.emplace_back("hello");
  d.emplace_back("world");
  d.emplace_back("test");

  CHECK_EQ("hello", d[key{0}].view());
  CHECK_EQ("world", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{0}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("world", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{1}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("worldx", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{2}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("worldx", d[key{1}].view());
  CHECK_EQ("testx", d[key{2}].view());
}

TEST_CASE("paged_vecvec mmap") {
  struct x {
    char x_{'x'};
  };

  auto t = cista::mmap_vec<x>{cista::mmap(std::tmpnam(nullptr))};
  t.push_back(x{'y'});
  CHECK_EQ(1, t.size());
  t.resize(5);
  CHECK_EQ(5, t.size());

  auto first = true;
  for (auto const& x : t) {
    if (first) {
      CHECK_EQ(x.x_, 'y');
      first = false;
    } else {
      CHECK_EQ(x.x_, 'x');
    }
  }

  using key = cista::strong<unsigned, struct x_>;
  using data_t = cista::paged<cista::mmap_vec<char>>;
  using idx_t = cista::mmap_vec<data_t::page_t>;

  auto idx = idx_t{cista::mmap{std::tmpnam(nullptr)}};
  auto data = data_t{cista::mmap_vec<char>{cista::mmap{std::tmpnam(nullptr)}}};
  auto d =
      cista::paged_vecvec<idx_t, data_t, key>{std::move(data), std::move(idx)};

  d.emplace_back("hello");
  d.emplace_back("world");
  d.emplace_back("test");

  CHECK_EQ("hello", d[key{0}].view());
  CHECK_EQ("world", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{0}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("world", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{1}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("worldx", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{2}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("worldx", d[key{1}].view());
  CHECK_EQ("testx", d[key{2}].view());
}

TEST_CASE("paged_vecvec vector") {
  using key = cista::strong<unsigned, struct x_>;
  using data_t = cista::paged<cista::raw::vector<char>>;
  using idx_t = cista::mmap_vec<data_t::page_t>;

  auto idx = idx_t{cista::mmap{std::tmpnam(nullptr)}};
  auto data = data_t{};
  auto d =
      cista::paged_vecvec<idx_t, data_t, key>{std::move(data), std::move(idx)};

  d.resize(3U);
  CHECK_EQ(3, d.size());

  d.emplace_back("hello");
  d.emplace_back("world");
  d.emplace_back("test");

  CHECK_EQ(6, d.size());

  CHECK_EQ("hello", d[key{3}].view());
  CHECK_EQ("world", d[key{4}].view());
  CHECK_EQ("test", d[key{5}].view());

  d[key{3}].push_back('x');
  CHECK_EQ("hellox", d[key{3}].view());
  CHECK_EQ("world", d[key{4}].view());
  CHECK_EQ("test", d[key{5}].view());

  d[key{4}].push_back('x');
  CHECK_EQ("hellox", d[key{3}].view());
  CHECK_EQ("worldx", d[key{4}].view());
  CHECK_EQ("test", d[key{5}].view());

  d[key{5}].push_back('x');
  CHECK_EQ("hellox", d[key{3}].view());
  CHECK_EQ("worldx", d[key{4}].view());
  CHECK_EQ("testx", d[key{5}].view());

  d.resize(0);
  d.emplace_back("hello");
  d.emplace_back("world");
  d.emplace_back("test");

  d[key{0}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("world", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{1}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("worldx", d[key{1}].view());
  CHECK_EQ("test", d[key{2}].view());

  d[key{2}].push_back('x');
  CHECK_EQ("hellox", d[key{0}].view());
  CHECK_EQ("worldx", d[key{1}].view());
  CHECK_EQ("testx", d[key{2}].view());
}
TEST_CASE("vecvec resize to fewer buckets removes their data") {
  auto v = cista::raw::vecvec<unsigned, int>{};
  v.emplace_back({1, 2});
  v.emplace_back({3, 4});

  v.resize(1U);
  CHECK(v.size() == 1U);
  CHECK(v.data_.size() == 2U);

  v.emplace_back({5});
  REQUIRE(v.size() == 2U);
  CHECK(v[0U] == cista::raw::make_vecvec<unsigned>(
                     std::vector<std::vector<int>>{{1, 2}})[0U]);
  REQUIRE(v[1U].size() == 1U);
  CHECK(*v[1U].begin() == 5);

  v.resize(4U);
  CHECK(v.size() == 4U);
  CHECK(v[1U].size() == 1U);
  CHECK(v[2U].empty());
  CHECK(v[3U].empty());

  v.resize(0U);
  CHECK(v.size() == 0U);
  CHECK(v.data_.empty());
}

TEST_CASE("vecvec resize without default constructor") {
  struct value {
    explicit value(int const x) : x_{x} {}
    int x_;
  };
  auto v = cista::raw::vecvec<unsigned, value>{};
  v.emplace_back({value{1}, value{2}});
  v.emplace_back({value{3}});
  v.resize(1U);
  v.resize(2U);
  CHECK(v.data_.size() == 2U);
  CHECK(v[0U].size() == 2U);
  CHECK(v[1U].empty());
}

TEST_CASE("vecvec at checks the number of buckets") {
  auto v = cista::raw::vecvec<unsigned, int>{};
  CHECK_THROWS(v.at(0U));

  v.emplace_back({1, 2});
  auto const& c = v;
  CHECK(v.at(0U).size() == 2U);
  CHECK(c.at(0U).size() == 2U);
  CHECK_THROWS(v.at(1U));
  CHECK_THROWS(c.at(1U));
}

TEST_CASE("make_vecvec") {
  using key = cista::strong<unsigned, struct x_>;
  using expected_t = std::vector<std::vector<int>>;

  auto const expected = expected_t{{1, 2}, {}, {3}};
  auto const check = [&](cista::raw::vecvec<key, int>& v) {
    REQUIRE_EQ(expected.size(), v.size());
    for (auto i = 0U; i != expected.size(); ++i) {
      CHECK(std::equal(begin(expected[i]), end(expected[i]), begin(v[key{i}]),
                       end(v[key{i}])));
    }
  };

  auto from_vector = cista::raw::make_vecvec<key>(expected);
  check(from_vector);

  using data_t = cista::paged<cista::raw::vector<int>>;
  using idx_t = cista::raw::vector<data_t::page_t>;
  auto paged = cista::paged_vecvec<idx_t, data_t, key>{};
  for (auto const& x : expected) {
    paged.emplace_back(x);
  }
  auto from_paged = cista::raw::make_vecvec(paged);
  static_assert(std::is_same_v<std::decay_t<decltype(from_paged)>,
                               cista::raw::vecvec<key, int>>);
  check(from_paged);

  auto multimap = cista::raw::mutable_fws_multimap<key, int>{};
  for (auto const& x : expected) {
    auto bucket = multimap.emplace_back();
    for (auto const y : x) {
      bucket.push_back(y);
    }
  }
  auto from_multimap = cista::raw::make_vecvec(multimap);
  static_assert(std::is_same_v<std::decay_t<decltype(from_multimap)>,
                               cista::raw::vecvec<key, int>>);
  check(from_multimap);
}

TEST_CASE("vecvec buckets compare contents, iterators positions") {
  using key = cista::strong<unsigned, struct x_>;
  auto d = cista::raw::vecvec<key, int>{};
  d.emplace_back(std::vector<int>{1, 2});
  d.emplace_back(std::vector<int>{3});
  d.emplace_back(std::vector<int>{1, 2});
  auto const& c = d;

  CHECK(d[key{0}] == d[key{2}]);
  CHECK(d[key{0}] != d[key{1}]);
  CHECK(c[key{0}] == c[key{2}]);
  CHECK(c[key{0}] != c[key{1}]);

  CHECK(d.begin() != d.begin() + 2);
  CHECK(c.begin() + 3 == c.end());
  CHECK(*(c.begin() + 2) == c[key{0}]);

  auto n = 0U;
  for (auto const b : c) {
    n += b.size();
  }
  CHECK(n == 5U);
}

TEST_CASE("paged_vecvec buckets compare contents, iterators positions") {
  using key = cista::strong<unsigned, struct x_>;
  using data_t = cista::paged<cista::raw::vector<int>>;
  using idx_t = cista::raw::vector<data_t::page_t>;
  auto d = cista::paged_vecvec<idx_t, data_t, key>{};
  d.emplace_back(std::vector<int>{1, 2});
  d.emplace_back(std::vector<int>{3});
  d.emplace_back(std::vector<int>{1, 2});
  auto const& c = d;

  CHECK(d[key{0}] == d[key{2}]);
  CHECK(d[key{0}] != d[key{1}]);
  CHECK(c[key{0}] == c[key{2}]);
  CHECK(c[key{0}] != c[key{1}]);

  CHECK(d.begin() != d.begin() + 2);
  CHECK(c.begin() + 3 == c.end());
  CHECK(*(c.begin() + 2) == c[key{0}]);

  auto n = 0U;
  for (auto const b : c) {
    n += b.size();
  }
  CHECK(n == 5U);

  auto const empty = cista::paged_vecvec<idx_t, data_t, key>{};
  CHECK(empty.begin() == empty.end());
}

// The strings are longer than the small string buffer: moving them out would
// leave empty strings in the source.
TEST_CASE("vecvec emplace_back only moves from temporary containers") {
  using vecvec_t = cista::raw::vecvec<unsigned, std::string>;
  auto const a = std::string(40U, 'a');
  auto const b = std::string(50U, 'b');

  // An lvalue is copied.
  auto src = std::vector<std::string>{a, b};
  auto v = vecvec_t{};
  v.emplace_back(src);
  CHECK(src == std::vector<std::string>{a, b});
  CHECK(v[0U].at(0U) == a);
  CHECK(v[0U].at(1U) == b);

  // v[0U] is a temporary, but only a view: the strings still belong to v.
  auto copy = vecvec_t{};
  copy.emplace_back(v[0U]);
  CHECK(v[0U].at(0U) == a);
  CHECK(v[0U].at(1U) == b);
  CHECK(copy[0U].at(1U) == b);

  // Strings of an expiring container are moved: the characters stay where they
  // are.
  auto const* chars = src[1U].data();
  v.emplace_back(std::move(src));
  CHECK(v[1U].at(1U) == b);
  CHECK(v[1U].at(1U).data() == chars);
}

// The four values fill the memory of the data vector exactly, so that adding
// the bucket again has to move the values that are being copied.
TEST_CASE("vecvec emplace_back of an own bucket") {
  auto v = cista::raw::vecvec<unsigned, unsigned>{};
  v.emplace_back(std::vector<unsigned>{1U, 2U, 3U, 4U});

  auto const& c = v;
  v.emplace_back(v[0U]);
  v.emplace_back(c[1U]);

  CHECK(v.size() == 3U);
  for (auto i = 0U; i != 3U; ++i) {
    CHECK(std::vector<unsigned>(v[i].begin(), v[i].end()) ==
          std::vector<unsigned>{1U, 2U, 3U, 4U});
  }
}

// Pages of two, four, ... entries: push_back of an entry of the bucket itself
// has to move the bucket to a bigger page while the entry is being read. The
// old page is reused for the free list, which overwrites its first bytes.
TEST_CASE("paged_vecvec bucket push_back of an own element") {
  using data_t = cista::paged<cista::raw::vector<unsigned>>;
  using idx_t = cista::raw::vector<data_t::page_t>;
  auto v = cista::paged_vecvec<idx_t, data_t, unsigned>{};
  v.emplace_back(std::vector<unsigned>{7U, 8U});

  for (auto i = 0U; i != 100U; ++i) {
    v[0U].push_back(v[0U][0U]);
  }

  CHECK(v[0U].size() == 102U);
  CHECK(v[0U][1U] == 8U);
  CHECK(std::count(v[0U].begin(), v[0U].end(), 7U) == 101);
}

// insert returns the position of the new element, not the one behind it.
TEST_CASE("paged_vecvec bucket insert returns the inserted element") {
  using data_t = cista::paged<cista::raw::vector<unsigned>>;
  using idx_t = cista::raw::vector<data_t::page_t>;
  auto v = cista::paged_vecvec<idx_t, data_t, unsigned>{};
  v.emplace_back(std::vector<unsigned>{1U, 2U, 3U});

  auto bucket = v[0U];

  // In the middle: 1 9 2 3
  auto it = bucket.insert(bucket.begin() + 1, 9U);
  CHECK(std::distance(bucket.begin(), it) == 1);
  CHECK(*it == 9U);

  // At the front: 8 1 9 2 3
  it = bucket.insert(bucket.begin(), 8U);
  CHECK(it == bucket.begin());
  CHECK(*it == 8U);

  // At the end: 8 1 9 2 3 7
  it = bucket.insert(bucket.end(), 7U);
  CHECK(std::distance(bucket.begin(), it) == 5);
  CHECK(*it == 7U);

  CHECK(std::vector<unsigned>(bucket.begin(), bucket.end()) ==
        std::vector<unsigned>{8U, 1U, 9U, 2U, 3U, 7U});
}

// 16 bit page sizes (default), pages hold up to 32768 elements.
using paged_uint = cista::paged<cista::raw::vector<std::uint32_t>>;
using paged_uint_vecvec =
    cista::paged_vecvec<cista::raw::vector<paged_uint::page_t>, paged_uint,
                        unsigned>;

// 70000 elements don't fit into the 16 bit size of a page: this has to be an
// error. A page for 70000 - 65536 = 4464 elements would overflow.
TEST_CASE("paged_vecvec bucket too large") {
  auto const max = std::vector<std::uint32_t>(32768U, 1U);
  auto const too_large = std::vector<std::uint32_t>(32769U, 2U);
  auto const overflow = std::vector<std::uint32_t>(70000U, 3U);

  auto v = paged_uint_vecvec{};
  v.emplace_back(max);
  CHECK_THROWS(v.emplace_back(too_large));
  CHECK_THROWS(v.emplace_back(overflow));
  CHECK_THROWS(v.insert(0U, overflow));

  // The first bucket is still the only one and complete.
  CHECK(v.size() == 1U);
  CHECK(v[0U].size() == 32768U);
  CHECK(v[0U].back() == 1U);
}

// The data has an 8 bit size type, so there can be 255 elements. A page that
// doesn't fit must throw: a size that starts at 0 again cuts off the data.
TEST_CASE("paged throws if the size type of the data is exhausted") {
  using data_t = cista::basic_mmap_vec<std::uint32_t, std::uint8_t>;
  using paged_t = cista::paged<data_t, std::uint8_t, std::uint8_t, 4U, 64U>;
  constexpr auto const FILENAME = "paged_exhausted.bin";

  {
    auto p = paged_t{data_t{cista::mmap{FILENAME}}};

    // Three pages with 64 elements each: 192 of 255 elements are used.
    auto const first = p.create_page(64U);
    *p.data(first) = 7U;
    p.create_page(64U);
    p.create_page(64U);
    CHECK(p.data_.size() == 192U);

    // 192 + 64 = 256 elements are one too many.
    CHECK_THROWS(p.create_page(64U));
    CHECK(p.data_.size() == 192U);

    // Smaller pages still fit, also when an existing page has to grow.
    auto const small = p.create_page(4U);
    CHECK(small.start_ == 192U);
    CHECK_THROWS(p.resize_page(small, 64U));
    CHECK(p.resize_page(small, 32U).start_ == 196U);
    CHECK(p.data_.size() == 228U);
    CHECK(*p.data(first) == 7U);
  }

  CHECK(std::filesystem::file_size(FILENAME) == 228U * sizeof(std::uint32_t));
  CHECK(std::remove(FILENAME) == 0);
}

// The elements have to be converted one by one if the source has another
// element type (16 bit) or doesn't store them next to each other (list, set).
TEST_CASE("paged_vecvec bucket from other containers") {
  auto v = paged_uint_vecvec{};
  v.emplace_back(std::vector<std::uint16_t>{1U, 2U, 3U});
  v.emplace_back(std::list<std::uint32_t>{4U, 5U, 6U});
  v.insert(0U, std::set<std::uint32_t>{9U, 8U, 7U});
  v.emplace_back(std::vector<std::uint32_t>{});

  auto const bucket = [&](unsigned const i) {
    return std::vector<std::uint32_t>(v[i].begin(), v[i].end());
  };
  CHECK(v.size() == 4U);
  CHECK(bucket(0U) == std::vector<std::uint32_t>{7U, 8U, 9U});
  CHECK(bucket(1U) == std::vector<std::uint32_t>{1U, 2U, 3U});
  CHECK(bucket(2U) == std::vector<std::uint32_t>{4U, 5U, 6U});
  CHECK(bucket(3U).empty());
}

// 5 buckets: the distance is 5 from begin to end and -5 from end to begin (not
// 2^32 - 5, the difference of the unsigned positions).
template <typename Vec>
void check_distance(Vec& v) {
  for (auto i = 0U; i != 5U; ++i) {
    v.emplace_back(std::vector<std::uint32_t>{i});
  }
  auto const& c = v;
  CHECK(v.end() - v.begin() == 5);
  CHECK(v.begin() - v.end() == -5);
  CHECK(c.end() - c.begin() == 5);
  CHECK(c.begin() - c.end() == -5);
}

TEST_CASE("vecvec and paged_vecvec negative iterator distance") {
  using key = cista::strong<unsigned, struct x_>;

  auto v = cista::raw::vecvec<unsigned, std::uint32_t>{};
  check_distance(v);

  auto s = cista::raw::vecvec<key, std::uint32_t>{};
  check_distance(s);

  auto p = paged_uint_vecvec{};
  check_distance(p);

  auto ps = cista::paged_vecvec<cista::raw::vector<paged_uint::page_t>,
                                paged_uint, key>{};
  check_distance(ps);
}

// The bucket starts are 16 bit numbers here. So there can be up to 65535
// entries in all buckets together. One more has to be an error: otherwise, the
// last bucket start would be 0 again.
TEST_CASE("vecvec more entries than the index type can count") {
  auto const full = std::vector<int>(65535U, 7);
  auto v = cista::raw::vecvec<std::uint16_t, int>{};
  v.emplace_back(full);
  CHECK(v.size() == 1U);
  CHECK(v[0U].size() == 65535U);

  SUBCASE("emplace_back container") {
    CHECK_THROWS(v.emplace_back(std::vector<int>{1}));
  }
  SUBCASE("emplace_back initializer list") {
    CHECK_THROWS(v.emplace_back({1}));
  }
  SUBCASE("bucket push_back") { CHECK_THROWS(v[0U].push_back(1)); }
  SUBCASE("bucket grow") { CHECK_THROWS(v[0U].grow(65536U)); }

  // The existing bucket doesn't change.
  CHECK(v.size() == 1U);
  CHECK(v[0U].size() == 65535U);
  CHECK(*(v[0U].end() - 1) == 7);

  // A larger index type can be chosen independently of the key.
  auto large = cista::raw::vecvec<std::uint16_t, int, std::uint32_t>{};
  large.emplace_back(full);
  large.emplace_back(full);
  CHECK(large[1U].size() == 65535U);
  CHECK(*(large[1U].end() - 1) == 7);
}

// The caller only passes a number here. So number of entries + new entries can
// be more than the largest std::size_t: 3 + max would be 2, and one of the 3
// existing entries would be removed.
TEST_CASE("vecvec huge bucket size") {
  constexpr auto const kMax = std::numeric_limits<std::size_t>::max();
  auto v = cista::raw::vecvec<std::uint32_t, int>{};
  v.emplace_back({1, 2, 3});

  CHECK_THROWS(v.add_back_sized(kMax));
  CHECK_THROWS(v[0U].grow(kMax));

  CHECK(v.size() == 1U);
  CHECK(v.data_.size() == 3U);
  CHECK(v[0U].size() == 3U);

  // A valid size still works.
  CHECK(v.add_back_sized(2U).size() == 2U);
  CHECK(v.size() == 2U);
}
