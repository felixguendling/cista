#include <iterator>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#if __has_include(<ranges>)
#include <ranges>
#endif

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/nvec.h"
#include "cista/serialization.h"
#include "cista/targets/buf.h"
#endif

TEST_CASE("nvec test") {
  constexpr auto const kMode =
      cista::mode::WITH_INTEGRITY | cista::mode::WITH_VERSION;

  struct transfer {
    bool operator==(transfer const& o) const { return o.i_ == i_; }
    int i_;
  };
  using container_t = cista::offset::nvec<std::uint32_t, transfer, 2>;

  cista::byte_buf buf;
  {
    container_t v;

    v.emplace_back(std::vector<std::vector<transfer>>{
        {transfer{1}, transfer{2}}, {transfer{3}, transfer{4}, transfer{5}}});
    v.emplace_back(std::vector<std::vector<transfer>>{
        {transfer{6}, transfer{7}},
        {transfer{8}, transfer{9}, transfer{10}},
        {transfer{11}}});
    v.emplace_back(std::vector<std::vector<transfer>>{
        {transfer{12}, transfer{13}},
        {transfer{14}, transfer{15}, transfer{16}},
        {transfer{17}}});
    buf = cista::serialize<kMode>(v);
  }

  auto const& v = *cista::deserialize<container_t, kMode>(buf);

  auto const all = std::vector<transfer>{
      transfer{1},  transfer{2},  transfer{3},  transfer{4},  transfer{5},
      transfer{6},  transfer{7},  transfer{8},  transfer{9},  transfer{10},
      transfer{11}, transfer{12}, transfer{13}, transfer{14}, transfer{15},
      transfer{16}, transfer{17}};
  auto l = 0U;
  for (auto i = 0U; i != v.size(); ++i) {
    for (auto j = 0U; j != v.size(i); ++j) {
      for (auto k = 0U; k != v.size(i, j); ++k) {
        CHECK_EQ(all[l++], v.at(i, j).at(k));
      }
    }
  }

  l = 0U;
  for (auto const a : v) {
    for (auto const b : a) {
      for (auto const c : b) {
        CHECK_EQ((all[l++]), c);
      }
    }
  }

  {
    auto const bucket = v.at(2U, 1U);
    auto const entries = {transfer{14}, transfer{15}, transfer{16}};
    CHECK(std::equal(begin(bucket), end(bucket), begin(entries), end(entries)));
  }

  {
    auto const bucket = v.at(2U, 2U);
    auto const entries = {transfer{17}};
    CHECK(std::equal(begin(bucket), end(bucket), begin(entries), end(entries)));
  }

  for (auto const& t : v.at(1U, 2U)) {
    CHECK_EQ(t.i_, 11);
  }
  CHECK_EQ(2U, v.size(0U));
  CHECK_EQ(3U, v.size(1U));
  CHECK_EQ(2U, v.size(0U, 0U));
  CHECK_EQ(3U, v.size(0U, 1U));
  CHECK_EQ(2U, v.size(1U, 0U));
  CHECK_EQ(3U, v.size(1U, 1U));
  CHECK_EQ(1U, v.size(1U, 2U));
  CHECK_EQ(2U, v.size(2U, 0U));
  CHECK_EQ(3U, v.size(2U, 1U));
  CHECK_EQ(1U, v.size(2U, 2U));

  CHECK_EQ(2U, v[0U].size());
  CHECK_EQ(3U, v[1U].size());
  CHECK_EQ(2U, v[0U][0U].size());
  CHECK_EQ(3U, v[0U][1U].size());
  CHECK_EQ(2U, v[1U][0U].size());
  CHECK_EQ(3U, v[1U][1U].size());
  CHECK_EQ(1U, v[1U][2U].size());
  CHECK_EQ(2U, v[2U][0U].size());
  CHECK_EQ(3U, v[2U][1U].size());
  CHECK_EQ(1U, v[2U][2U].size());
}

TEST_CASE("nvec at checks the number of outer buckets") {
  auto v = cista::raw::nvec<unsigned, unsigned, 2U>{};
  CHECK_THROWS(v.at(0U, 0U));

  v.emplace_back(std::vector<std::vector<unsigned>>{{1U, 2U}, {3U}});
  auto const& c = v;
  CHECK(v.at(0U, 1U).size() == 1U);
  CHECK(c.at(0U, 1U).size() == 1U);
  for (auto const i : {1U, std::numeric_limits<unsigned>::max()}) {
    CHECK_THROWS(v.at(i, 0U));
    CHECK_THROWS(c.at(i, 0U));
  }
}

TEST_CASE("nvec iterator traits") {
  auto v = cista::raw::nvec<unsigned, unsigned, 2U>{};
  v.emplace_back(std::vector<std::vector<unsigned>>{{1U, 2U}, {}, {3U}});
  auto w = cista::raw::nvec<unsigned, unsigned, 3U>{};
  w.emplace_back(std::vector<std::vector<std::vector<unsigned>>>{
      {{1U, 2U}, {3U}}, {{4U}}});

  auto const check = [](auto level, std::vector<std::size_t> const& expected) {
    using it_t = decltype(level.begin());
    static_assert(std::is_same_v<typename std::iterator_traits<it_t>::reference,
                                 decltype(*level.begin())>);
    static_assert(
        std::is_same_v<typename std::iterator_traits<it_t>::value_type,
                       std::decay_t<decltype(*level.begin())>>);
    CHECK_EQ(static_cast<std::ptrdiff_t>(expected.size()),
             std::distance(level.begin(), level.end()));
    auto sizes = std::vector<std::size_t>{};
    for (auto it = level.begin(); it != level.end(); ++it) {
      sizes.push_back((*it).size());
    }
    CHECK_EQ(expected, sizes);
  };
  check(v[0U], {2U, 0U, 1U});
  check(std::as_const(v)[0U], {2U, 0U, 1U});
  check(w[0U], {2U, 1U});
  check(std::as_const(w)[0U], {2U, 1U});
}

#if defined(__cpp_lib_ranges_zip)
TEST_CASE("nvec ranges test") {
  auto x = cista::raw::nvec<unsigned, unsigned, 3U>{};
  auto y = cista::raw::nvec<unsigned, unsigned, 2U>{};

  auto const expected_lhs = std::vector<std::vector<std::vector<unsigned>>>{
      {{1U, 2U}, {3U}},
      {{4U}},
  };
  auto const expected_rhs =
      std::vector<std::vector<unsigned>>{{10U, 20U}, {30U}};

  x.emplace_back(expected_lhs);
  y.emplace_back(expected_rhs);

  auto zipped = std::views::zip(x[0], y[0]);
  auto expected_zip = std::views::zip(expected_lhs, expected_rhs);

  auto const rows_match = std::ranges::equal(
      zipped, expected_zip,
      [](auto const& actual_pair, auto const& expected_pair) {
        auto const& [lhs_rows, rhs_bucket] = actual_pair;
        auto const& [lhs_expected_rows, rhs_expected_bucket] = expected_pair;
        auto const lhs_match = std::ranges::equal(
            lhs_rows, lhs_expected_rows,
            [](auto const& lhs_row_bucket, auto const& rhs_row_bucket) {
              return std::ranges::equal(lhs_row_bucket, rhs_row_bucket);
            });
        auto const rhs_match =
            std::ranges::equal(rhs_bucket, rhs_expected_bucket);
        return lhs_match && rhs_match;
      });
  CHECK(rows_match);
}
#endif

TEST_CASE("nvec buckets compare contents, iterators positions") {
  auto v = cista::raw::nvec<unsigned, unsigned, 2U>{};
  v.emplace_back(std::vector<std::vector<unsigned>>{{1U, 2U}, {3U}});
  v.emplace_back(std::vector<std::vector<unsigned>>{{1U, 2U}, {3U}});
  v.emplace_back(std::vector<std::vector<unsigned>>{{1U, 2U}});
  auto const& c = v;

  CHECK(v[0U] == v[1U]);
  CHECK(v[0U] != v[2U]);
  CHECK(c[0U] == c[1U]);
  CHECK(c[0U] != c[2U]);
  CHECK(v[0U][0U] == v[2U][0U]);
  CHECK(v[0U][0U] != v[0U][1U]);
  CHECK(v.at(0U, 0U) == v.at(1U, 0U));

  CHECK(v.begin() != v.begin() + 1);
  CHECK(c.begin() + 3 == c.end());
  CHECK(*(c.begin() + 1) == c[0U]);
  CHECK(v[0U].begin() != v[0U].begin() + 1);
}

// size(i, j, ...) is the size of the bucket selected by the given indices. The
// outer index has to be compared with the number of outer buckets, and every
// further index goes one level down.
TEST_CASE("nvec size with three dimensions") {
  auto v = cista::raw::nvec<unsigned, unsigned, 3U>{};
  CHECK_THROWS(v.size(0U));

  v.emplace_back(std::vector<std::vector<std::vector<unsigned>>>{
      {{1U, 2U, 3U}, {4U}}, {{5U, 6U}}, {}});
  v.emplace_back(
      std::vector<std::vector<std::vector<unsigned>>>{{{}, {7U}, {8U, 9U}}});

  // Outer buckets: 3 and 1 entries.
  CHECK(v.size() == 2U);
  CHECK(v.size(0U) == 3U);
  CHECK(v.size(1U) == 1U);

  // Middle level: the third entry of the first bucket is empty.
  CHECK(v.size(0U, 0U) == 2U);
  CHECK(v.size(0U, 1U) == 1U);
  CHECK(v.size(0U, 2U) == 0U);
  CHECK(v.size(1U, 0U) == 3U);

  // Innermost level: number of values.
  CHECK(v.size(0U, 0U, 0U) == 3U);
  CHECK(v.size(0U, 0U, 1U) == 1U);
  CHECK(v.size(0U, 1U, 0U) == 2U);
  CHECK(v.size(1U, 0U, 0U) == 0U);
  CHECK(v.size(1U, 0U, 1U) == 1U);
  CHECK(v.size(1U, 0U, 2U) == 2U);

  // Only two outer buckets exist, although the index vectors are longer.
  CHECK_THROWS(v.size(2U));
  CHECK_THROWS(v.size(2U, 0U));
  CHECK_THROWS(v.size(2U, 0U, 0U));
}

// Same check for two dimensions: with one outer bucket, index 1 is invalid.
TEST_CASE("nvec size checks the number of outer buckets") {
  auto v = cista::raw::nvec<unsigned, unsigned, 2U>{};
  v.emplace_back(std::vector<std::vector<unsigned>>{{1U, 2U}, {3U}, {4U}});

  CHECK(v.size(0U) == 3U);
  CHECK(v.size(0U, 0U) == 2U);
  for (auto const i : {1U, 2U, std::numeric_limits<unsigned>::max()}) {
    CHECK_THROWS(v.size(i));
    CHECK_THROWS(v.size(i, 0U));
  }
}

// The strings are longer than the small string buffer: moving them out would
// leave empty strings in the source.
TEST_CASE("nvec emplace_back leaves the source unchanged") {
  using nvec_t = cista::raw::nvec<unsigned, std::string, 2U>;
  auto const a = std::string(40U, 'a');
  auto const b = std::string(50U, 'b');

  // A container of containers.
  auto src = std::vector<std::vector<std::string>>{{a}, {b, a}};
  auto v = nvec_t{};
  v.emplace_back(src);
  CHECK(src == std::vector<std::vector<std::string>>{{a}, {b, a}});
  CHECK(v[0U][1U].at(0U) == b);

  // v[0U] is a temporary, but only a view: the strings still belong to v.
  auto copy = nvec_t{};
  copy.emplace_back(v[0U]);
  CHECK(v[0U][0U].at(0U) == a);
  CHECK(v[0U][1U].at(0U) == b);
  CHECK(copy[0U][1U].at(0U) == b);
}

// The four values fill the memory of the data vector exactly, so that adding
// the bucket again has to move the values that are being copied.
TEST_CASE("nvec emplace_back of an own bucket") {
  auto v = cista::raw::nvec<unsigned, unsigned, 2U>{};
  v.emplace_back(std::vector<std::vector<unsigned>>{{1U, 2U, 3U}, {4U}});

  auto const& c = v;
  v.emplace_back(v[0U]);
  v.emplace_back(c[1U]);

  CHECK(v.size() == 3U);
  for (auto i = 0U; i != 3U; ++i) {
    CHECK(v.size(i) == 2U);
    CHECK(v[i][0U].size() == 3U);
    CHECK(v[i][0U].at(0U) == 1U);
    CHECK(v[i][0U].at(2U) == 3U);
    CHECK(v[i][1U].size() == 1U);
    CHECK(v[i][1U].at(0U) == 4U);
  }
}

// One entry with 2 buckets: the distance is 2 from begin to end and -2 from end
// to begin (not 2^32 - 2, the difference of the unsigned positions).
TEST_CASE("nvec negative iterator distance") {
  auto v = cista::raw::nvec<unsigned, unsigned, 2U>{};
  v.emplace_back(std::vector<std::vector<unsigned>>{{1U, 2U}, {3U}});

  auto bucket = v[0U];
  CHECK(bucket.end() - bucket.begin() == 2);
  CHECK(bucket.begin() - bucket.end() == -2);

  auto const& c = v;
  auto const const_bucket = c[0U];
  CHECK(const_bucket.end() - const_bucket.begin() == 2);
  CHECK(const_bucket.begin() - const_bucket.end() == -2);
}

// The index has 16 bit numbers here: up to 65535 entries.
TEST_CASE("nvec more entries than the index type can count") {
  using buckets = std::vector<std::vector<int>>;
  auto v = cista::raw::nvec<std::uint16_t, int, 2U>{};
  v.emplace_back(buckets{std::vector<int>(65535U, 7)});
  CHECK(v[0U][0U].size() == 65535U);
  CHECK_THROWS(v.emplace_back(buckets{{1}}));
  CHECK(v[0U][0U].size() == 65535U);
}
