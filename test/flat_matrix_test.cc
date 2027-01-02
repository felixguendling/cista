// The single header does not contain flat_matrix.
#ifndef SINGLE_HEADER

#include "doctest.h"

#include <cstdint>
#include <vector>

#include "cista/containers/flat_matrix.h"

// Rows and columns fit into 32 bits, but not the number of entries: 2^16 * 2^16
// = 2^32 would be 0 as 32 bit number.
TEST_CASE("flat_matrix with too many entries") {
  auto const n = std::uint32_t{65536U};
  CHECK_THROWS(cista::raw::make_flat_matrix<char>(n, n));
  CHECK_THROWS(cista::offset::make_flat_matrix<char>(n, n));

  // A failed resize doesn't change the matrix.
  auto m = cista::raw::make_flat_matrix<char>(2U, 3U, 'a');
  CHECK_THROWS(m.resize(n, n));
  CHECK(m.n_rows_ == 2U);
  CHECK(m.n_columns_ == 3U);
  CHECK(m.entries_.size() == 6U);
  CHECK(m(1U, 2U) == 'a');

  // No rows or no columns: no entries.
  m.resize(0U, 5U);
  CHECK(m.entries_.size() == 0U);
  m.resize(5U, 0U);
  CHECK(m.entries_.size() == 0U);
}

TEST_CASE("flat_matrix row iteration") {
  auto m = cista::offset::make_flat_matrix<int>(2U, 3U);
  for (auto i = 0U; i != 6U; ++i) {
    m.entries_[i] = static_cast<int>(i);
  }

  auto row = m[1U];
  for (auto& x : row) {
    x *= 10;
  }
  CHECK(std::vector<int>(row.begin(), row.end()) ==
        std::vector<int>{30, 40, 50});

  // The row before is not touched.
  auto const& c = m;
  auto const first = c[0U];
  CHECK(std::vector<int>(begin(first), end(first)) ==
        std::vector<int>{0, 1, 2});

  // A row without columns is empty.
  auto empty = cista::raw::make_flat_matrix<int>(2U, 0U);
  CHECK(empty[1U].begin() == empty[1U].end());
}

#endif
