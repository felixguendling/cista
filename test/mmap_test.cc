#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/mmap_vec.h"
#include "cista/mmap.h"
#include "cista/targets/file.h"
#endif

TEST_CASE("mmap copy on write preserves the backing file") {
  constexpr auto const FILENAME = "mmap_copy_on_write.bin";
  auto const original = std::string(32769U, 'a');

  std::remove(FILENAME);
  {
    cista::file f{FILENAME, "w+"};
    f.write(original.data(), original.size(), 1U);
  }
  auto const checksum = cista::file{FILENAME, "r"}.checksum();

  for (auto const read_only : {false, true}) {
    if (read_only) {
      std::filesystem::permissions(FILENAME,
                                   std::filesystem::perms::owner_read);
    }

    {
      auto mapped =
          cista::mmap{FILENAME, cista::mmap::protection::COPY_ON_WRITE};
      REQUIRE(mapped.size() == original.size());
      CHECK(mapped.view() == original);
      mapped[0] = 'b';
      mapped.data()[16384U] = 'c';
      mapped[mapped.size() - 1U] = 'd';
      CHECK(mapped[0] == 'b');
      CHECK(mapped[16384U] == 'c');
      CHECK(mapped[mapped.size() - 1U] == 'd');
      CHECK(cista::file{FILENAME, "r"}.checksum() == checksum);

      mapped.sync();
      CHECK(cista::file{FILENAME, "r"}.checksum() == checksum);

      auto independent =
          cista::mmap{FILENAME, cista::mmap::protection::COPY_ON_WRITE};
      CHECK(independent.view() == original);
      independent[0] = 'e';
      CHECK(mapped[0] == 'b');

      auto moved = std::move(mapped);
      CHECK(moved[0] == 'b');
      CHECK(moved[16384U] == 'c');
      CHECK(moved[moved.size() - 1U] == 'd');
    }

    CHECK(cista::file{FILENAME, "r"}.checksum() == checksum);
    CHECK(cista::file{FILENAME, "r"}.size() == original.size());
  }

  std::filesystem::permissions(FILENAME, std::filesystem::perms::owner_write,
                               std::filesystem::perm_options::add);
  CHECK(std::remove(FILENAME) == 0);
}

TEST_CASE("mmap copy on write rejects resize and reserve") {
  constexpr auto const FILENAME = "mmap_copy_on_write_resize.bin";

  std::remove(FILENAME);
  for (auto const& original : {std::string{}, std::string{"file data"}}) {
    {
      cista::file f{FILENAME, "w+"};
      f.write(original.data(), original.size(), 1U);
    }
    auto const checksum = cista::file{FILENAME, "r"}.checksum();

    {
      auto mapped =
          cista::mmap{FILENAME, cista::mmap::protection::COPY_ON_WRITE};
      for (auto const size :
           {std::size_t{0U}, original.size(), original.size() + 1U}) {
        CHECK_THROWS_AS(mapped.resize(size), cista::cista_exception);
        CHECK_THROWS_AS(mapped.reserve(size), cista::cista_exception);
        CHECK(mapped.size() == original.size());
      }
      mapped.sync();
      CHECK(cista::file{FILENAME, "r"}.checksum() == checksum);
    }

    CHECK(cista::file{FILENAME, "r"}.checksum() == checksum);
    CHECK(cista::file{FILENAME, "r"}.size() == original.size());
  }

  CHECK(std::remove(FILENAME) == 0);
}

#if defined(__linux__)
// Scenario: a writable mapping grows to 1 MiB and then shrinks to 1 byte, so
// the mapping stays 1 MiB large while only 1 byte is used. The destructor has
// to unmap all of it (not only the used byte, which would leave the tail
// mapped until exit and keep the file alive after it is removed) and truncate
// the file to the used size.
TEST_CASE("mmap destructor unmaps the whole mapping") {
  constexpr auto const FILENAME = "mmap_unmap_whole_mapping.bin";

  std::remove(FILENAME);
  {
    auto mapped = cista::mmap{FILENAME, cista::mmap::protection::WRITE};
    mapped.resize(1U << 20U);
    mapped.resize(1U);
  }

  // The file is truncated to the used size.
  CHECK(cista::file{FILENAME, "r"}.size() == 1U);

  // No mapping of the file is left: /proc/self/maps lists every mapped file
  // with its canonical path.
  auto const path = std::filesystem::canonical(FILENAME).string();
  auto maps = std::ifstream{"/proc/self/maps"};
  auto line = std::string{};
  auto still_mapped = false;
  while (std::getline(maps, line)) {
    still_mapped = still_mapped || line.find(path) != std::string::npos;
  }
  CHECK(!still_mapped);

  CHECK(std::remove(FILENAME) == 0);
}
#endif

// Growing maps the file again, usually at another address. The added value is
// an element of the vector itself, so it must be read before that happens.
TEST_CASE("mmap_vec add an own element") {
  constexpr auto const FILENAME = "mmap_vec_own_element.bin";

  std::remove(FILENAME);
  {
    auto v = cista::mmap_vec<unsigned>{
        cista::mmap{FILENAME, cista::mmap::protection::WRITE}};
    v.push_back(7U);
    v.push_back(8U);

    // 2 + 3 * 5,000 elements: the mapping grows many times, also beyond a page.
    for (auto i = 0U; i != 5000U; ++i) {
      v.push_back(v[0U]);
      v.emplace_back(v[0U]);
      v.insert(v.end(), v[0U]);
    }

    CHECK(v.size() == 15002U);
    CHECK(v[1U] == 8U);
    auto n_sevens = 0U;
    for (auto const x : v) {
      n_sevens += x == 7U ? 1U : 0U;
    }
    CHECK(n_sevens == 15001U);
  }
  CHECK(std::remove(FILENAME) == 0);
}

// insert returns the position of the (first) new element, not the one behind.
TEST_CASE("mmap_vec insert returns the inserted element") {
  constexpr auto const FILENAME = "mmap_vec_insert.bin";

  std::remove(FILENAME);
  {
    auto v = cista::mmap_vec<unsigned>{
        cista::mmap{FILENAME, cista::mmap::protection::WRITE}};
    v.push_back(1U);
    v.push_back(2U);
    v.push_back(3U);

    // One element: 1 9 2 3
    auto* it = v.insert(v.begin() + 1, 9U);
    CHECK(std::distance(v.begin(), it) == 1);
    CHECK(*it == 9U);

    // Two elements from input iterators: 1 5 6 9 2 3
    auto in = std::istringstream{"5 6"};
    it = v.insert(v.begin() + 1, std::istream_iterator<unsigned>{in},
                  std::istream_iterator<unsigned>{});
    CHECK(std::distance(v.begin(), it) == 1);
    CHECK(*it == 5U);

    CHECK(std::vector<unsigned>(v.begin(), v.end()) ==
          std::vector<unsigned>{1U, 5U, 6U, 9U, 2U, 3U});
  }
  CHECK(std::remove(FILENAME) == 0);
}

// reserve only prepares memory. The file must contain the used elements when
// the vector is closed, not the reserved ones.
TEST_CASE("mmap_vec reserve does not change the size of the file") {
  constexpr auto const FILENAME = "mmap_vec_reserve.bin";

  std::remove(FILENAME);
  {
    auto v = cista::mmap_vec<unsigned>{
        cista::mmap{FILENAME, cista::mmap::protection::WRITE}};
    v.push_back(7U);
    v.push_back(8U);

    // More than a page, so that the file is mapped again.
    v.reserve(5000U);
    CHECK(v.size() == 2U);

    // Reserving less than the size must not remove elements.
    v.reserve(1U);
    CHECK(v.size() == 2U);
  }
  CHECK(cista::file{FILENAME, "r"}.size() == 2U * sizeof(unsigned));

  // Elements added after reserve, in all possible ways, are in the file, too.
  {
    auto v = cista::mmap_vec<unsigned>{
        cista::mmap{FILENAME, cista::mmap::protection::MODIFY}};
    CHECK(v.size() == 2U);
    v.reserve(5000U);
    v.push_back(9U);
    v.emplace_back(10U);
    v.insert(v.end(), 11U);
    auto const more = std::vector<unsigned>{12U, 13U};
    v.insert(v.end(), more.begin(), more.end());
    auto in = std::istringstream{"14 15"};
    v.insert(v.end(), std::istream_iterator<unsigned>{in},
             std::istream_iterator<unsigned>{});
  }
  {
    auto const v = cista::mmap_vec<unsigned>{
        cista::mmap{FILENAME, cista::mmap::protection::READ}};
    CHECK(std::vector<unsigned>(v.begin(), v.end()) ==
          std::vector<unsigned>{7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U, 15U});
  }
  CHECK(std::remove(FILENAME) == 0);
}

// A vector with an 8 bit size type can have 255 elements. Adding more must
// throw before the file is resized: a size that starts at 0 again cuts off the
// file.
TEST_CASE("mmap_vec throws if the size type is exhausted") {
  using vec_t = cista::basic_mmap_vec<std::uint16_t, std::uint8_t>;
  constexpr auto const FILENAME = "mmap_vec_exhausted.bin";
  auto const open = [&]() {
    return vec_t{cista::mmap{FILENAME, cista::mmap::protection::MODIFY}};
  };
  auto const write_elements = [&](std::size_t const n) {
    auto m = cista::mmap{FILENAME, cista::mmap::protection::WRITE};
    m.resize(n * sizeof(std::uint16_t));
    std::memset(m.data(), 1, m.size());
  };

  // 253 elements: there is space for exactly two more.
  write_elements(253U);
  {
    auto v = open();
    auto const three = std::vector<std::uint16_t>{7U, 8U, 9U};
    CHECK_THROWS(v.insert(v.end(), three.begin(), three.end()));
    CHECK(v.size() == 253U);

    v.insert(v.end(), three.begin(), three.begin() + 2);
    CHECK(v.size() == 255U);

    CHECK_THROWS(v.push_back(9U));
    CHECK_THROWS(v.emplace_back(std::uint16_t{9U}));
    CHECK_THROWS(v.insert(v.end(), std::uint16_t{9U}));
    CHECK_THROWS(v.insert(v.end(), three.begin(), three.begin() + 1));
    auto in = std::istringstream{"9"};
    CHECK_THROWS(v.insert(v.end(), std::istream_iterator<std::uint16_t>{in},
                          std::istream_iterator<std::uint16_t>{}));
    CHECK(v.size() == 255U);
  }

  // Everything that was added before is still in the file.
  CHECK(std::filesystem::file_size(FILENAME) == 255U * sizeof(std::uint16_t));
  {
    auto const v = open();
    CHECK(v.size() == 255U);
    CHECK(v[0U] == 0x0101U);
    CHECK(v[253U] == 7U);
    CHECK(v[254U] == 8U);
  }

  // A file with 256 elements can't be opened and isn't changed.
  write_elements(256U);
  CHECK_THROWS(open());
  CHECK(std::filesystem::file_size(FILENAME) == 256U * sizeof(std::uint16_t));

  CHECK(std::remove(FILENAME) == 0);
}

// The mapping has a size of 8 bytes (next power of two), 5 are used. The
// assignment has to close the old file: its size is 5 afterwards and it can be
// removed (Windows: only if it is not open anymore).
TEST_CASE("mmap move assignment closes the old file") {
  constexpr auto const A = "mmap_move_assign_a.bin";
  constexpr auto const B = "mmap_move_assign_b.bin";

  {
    auto a = cista::mmap{A, cista::mmap::protection::WRITE};
    a.resize(5U);
    std::memcpy(a.data(), "aaaaa", 5U);

    auto b = cista::mmap{B, cista::mmap::protection::WRITE};
    b.resize(3U);
    std::memcpy(b.data(), "bbb", 3U);

    a = std::move(b);
    CHECK(std::filesystem::file_size(A) == 5U);
    CHECK(std::remove(A) == 0);
    CHECK(a.view() == "bbb");

    // Moving a mapping to itself keeps it.
    auto& same = a;
    a = std::move(same);
    CHECK(a.view() == "bbb");
  }

  CHECK(std::filesystem::file_size(B) == 3U);
  CHECK(std::remove(B) == 0);
}

// The same with the vector that uses the mapping.
TEST_CASE("mmap_vec move assignment closes the old file") {
  constexpr auto const A = "mmap_vec_move_assign_a.bin";
  constexpr auto const B = "mmap_vec_move_assign_b.bin";

  {
    auto a = cista::mmap_vec<std::uint32_t>{cista::mmap{A}};
    for (auto const x : {1U, 2U, 3U}) {
      a.push_back(x);
    }

    a = cista::mmap_vec<std::uint32_t>{cista::mmap{B}};
    CHECK(std::filesystem::file_size(A) == 3U * sizeof(std::uint32_t));
    a.push_back(4U);
    CHECK(a.size() == 1U);
    CHECK(a[0U] == 4U);
  }

  CHECK(std::filesystem::file_size(B) == sizeof(std::uint32_t));
  CHECK(std::remove(A) == 0);
  CHECK(std::remove(B) == 0);
}
