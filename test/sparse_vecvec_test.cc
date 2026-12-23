#include <cstdint>
#include <algorithm>
#include <stdexcept>
#include <vector>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/sparse_vecvec.h"
#include "cista/containers/vecvec.h"
#include "cista/serialization.h"
#include "cista/strong.h"
#include "cista/targets/buf.h"
#endif

using sparse_key = cista::strong<std::uint32_t, struct sparse_key_>;

template <typename A, typename B>
bool sparse_vecvec_equal(A const& a, B const& b) {
  return std::equal(std::begin(a), std::end(a), std::begin(b), std::end(b));
}

// 2000 keys, most of them with the empty default bucket. Non-empty buckets at
// every 97th key and around the first key frame boundary (511, 512) and at the
// last key (1999), so lookups cross key frames and partial 64 bit words.
std::vector<std::vector<int>> sparse_vecvec_reference() {
  auto ref = std::vector<std::vector<int>>{};
  for (auto i = 0U; i != 2000U; ++i) {
    if (i % 97U == 0U || i == 511U || i == 512U || i == 1999U) {
      ref.push_back({static_cast<int>(i), -static_cast<int>(i)});
    } else {
      ref.push_back({});
    }
  }
  return ref;
}

TEST_CASE("sparse_vecvec matches reference") {
  auto const ref = sparse_vecvec_reference();

  auto v = cista::raw::sparse_vecvec<sparse_key, int>::with_default({});
  for (auto const& x : ref) {
    v.emplace_back(x);
  }

  // Only the default bucket and the 24 non-empty buckets are stored.
  REQUIRE(v.size() == ref.size());
  CHECK(v.data_.size() == 25U);

  // Random access, iteration and at() all see the reference buckets.
  for (auto i = 0U; i != ref.size(); ++i) {
    CHECK(sparse_vecvec_equal(ref[i], v[sparse_key{i}]));
  }
  auto i = 0U;
  for (auto const b : v) {
    CHECK(sparse_vecvec_equal(ref[i], b));
    ++i;
  }
  CHECK(i == ref.size());
  CHECK(sparse_vecvec_equal(ref[1999U], v.at(sparse_key{1999U})));
  CHECK_THROWS_AS(v.at(sparse_key{2000U}), std::out_of_range);
}

TEST_CASE("sparse_vecvec non-empty default") {
  // Default bucket {7}: keys 0 and 2 equal the default and store nothing,
  // keys 1 ({1, 2}) and 3 ({}) differ from it and get their own bucket.
  auto v = cista::raw::sparse_vecvec<sparse_key, int>::with_default({7});
  v.emplace_back(std::vector<int>{7});
  v.emplace_back(std::vector<int>{1, 2});
  v.emplace_back(std::vector<int>{7});
  v.emplace_back(std::vector<int>{});

  REQUIRE(v.size() == 4U);
  CHECK(v.data_.size() == 3U);
  CHECK(sparse_vecvec_equal(std::vector<int>{7}, v[sparse_key{0U}]));
  CHECK(sparse_vecvec_equal(std::vector<int>{1, 2}, v[sparse_key{1U}]));
  CHECK(sparse_vecvec_equal(std::vector<int>{7}, v[sparse_key{2U}]));
  CHECK(v[sparse_key{3U}].empty());
}

TEST_CASE("sparse_vecvec resize") {
  // Bulk resize (default keys up to the given size) must produce the same
  // bit vector and key frames as adding the default keys one by one. The
  // jumps start inside a block (700, 1500) and end exactly on a key frame
  // boundary (1536) to cover partial blocks and boundaries.
  auto bulk = cista::raw::sparse_vecvec<sparse_key, int>::with_default({});
  auto single = cista::raw::sparse_vecvec<sparse_key, int>::with_default({});
  auto const fill_single = [&](std::uint32_t const n) {
    while (single.size() < n) {
      single.add_key(false);
    }
  };

  bulk.resize(700U);
  fill_single(700U);
  bulk.emplace_back({1});
  single.emplace_back({1});
  bulk.resize(1500U);
  fill_single(1500U);
  bulk.emplace_back({2, 3});
  single.emplace_back({2, 3});
  bulk.resize(1536U);
  fill_single(1536U);
  bulk.emplace_back({4});
  single.emplace_back({4});
  bulk.resize(3000U);
  fill_single(3000U);

  // Shrinking is not supported: resize to a smaller size keeps all keys.
  bulk.resize(10U);

  REQUIRE(bulk.size() == 3000U);
  CHECK(bulk.has_bucket_ == single.has_bucket_);
  CHECK(sparse_vecvec_equal(bulk.key_frames_, single.key_frames_));
  CHECK(bulk.data_.size() == 4U);
  for (auto i = 0U; i != bulk.size(); ++i) {
    CHECK(sparse_vecvec_equal(bulk[sparse_key{i}], single[sparse_key{i}]));
  }
  CHECK(sparse_vecvec_equal(std::vector<int>{1}, bulk[sparse_key{700U}]));
  CHECK(sparse_vecvec_equal(std::vector<int>{2, 3}, bulk[sparse_key{1500U}]));
  CHECK(sparse_vecvec_equal(std::vector<int>{4}, bulk[sparse_key{1536U}]));
  CHECK(bulk[sparse_key{2999U}].empty());
}

TEST_CASE("sparse_vecvec from buckets") {
  // make_sparse_vecvec keeps the key type of the source vecvec and uses the
  // empty bucket as default: only key 1 gets a bucket.
  auto src = cista::raw::vecvec<sparse_key, int>{};
  src.emplace_back(std::vector<int>{});
  src.emplace_back(std::vector<int>{3});
  src.emplace_back(std::vector<int>{});

  auto const v = cista::raw::make_sparse_vecvec(src);
  static_assert(std::is_same_v<std::decay_t<decltype(v)>,
                               cista::raw::sparse_vecvec<sparse_key, int>>);
  REQUIRE(v.size() == 3U);
  CHECK(v.data_.size() == 2U);
  CHECK(v[sparse_key{0U}].empty());
  CHECK(sparse_vecvec_equal(std::vector<int>{3}, v[sparse_key{1U}]));
  CHECK(v[sparse_key{2U}].empty());
}

TEST_CASE("sparse_vecvec serialization") {
  // The reference from above survives a serialize / deserialize round trip
  // (offset mode, with integrity check and version).
  constexpr auto const kMode =
      cista::mode::WITH_INTEGRITY | cista::mode::WITH_VERSION;
  using container_t = cista::offset::sparse_vecvec<sparse_key, int>;

  auto const ref = sparse_vecvec_reference();
  cista::byte_buf buf;
  {
    auto v = container_t::with_default({});
    for (auto const& x : ref) {
      v.emplace_back(x);
    }
    buf = cista::serialize<kMode>(v);
  }

  auto const& v = *cista::deserialize<container_t, kMode>(buf);
  REQUIRE(v.size() == ref.size());
  CHECK(v.data_.size() == 25U);
  for (auto i = 0U; i != ref.size(); ++i) {
    CHECK(sparse_vecvec_equal(ref[i], v[sparse_key{i}]));
  }
}
