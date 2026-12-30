#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/vector.h"
#include "cista/reflection/for_each_field.h"
#include "cista/serialization.h"
#include "cista/targets/file.h"
#endif

using namespace cista;

TEST_CASE("file") {
  struct test {
    int a_ = 1;
    int b_ = 2;
    int c_ = 3;
  } t;

  struct test1 {
    uint64_t number_ = 77;
  } t1;

  auto start = cista::offset_t{};
  {
    file f{"test.bin", "w+"};
    start = f.write(&t, sizeof(t), std::alignment_of_v<test>);
    for_each_field(t, [start, i = 11, &t, &f](auto&& m) mutable {
      f.write(
          static_cast<size_t>(start + static_cast<offset_t>(
                                          reinterpret_cast<std::intptr_t>(&m) -
                                          reinterpret_cast<std::intptr_t>(&t))),
          i++);
    });

    start = f.write(&t1, sizeof(t1), std::alignment_of_v<test1>);
  }

  int i;
  std::ifstream f{"test.bin", std::ios_base::binary};
  for (int j = 0; j < 3; ++j) {
    f.read(reinterpret_cast<char*>(&i), sizeof(i));
    CHECK(i == 11 + j);
  }

  uint64_t number;
  f.seekg(start);
  f.read(reinterpret_cast<char*>(&number), sizeof(number));
  CHECK(number == 77);
}

// 800 kB of integers. While saving to a file, the check sum is computed in
// blocks of 512 kB that are read from the file. While loading, it is computed
// from memory. Both have to give the same result, whatever hash is used:
// otherwise, loading fails with "invalid checksum".
TEST_CASE("check sum of a file with more than one block") {
  constexpr auto const FILENAME = "large_checksum.bin";
  constexpr auto const MODE = mode::WITH_STATIC_VERSION | mode::WITH_INTEGRITY;

  auto v = offset::vector<std::uint64_t>{};
  for (auto i = 0U; i != 100000U; ++i) {
    v.push_back(i);
  }

  {
    auto f = file{FILENAME, "w+"};
    serialize<MODE>(f, v);
  }

  auto b = file{FILENAME, "r"}.content();
  CHECK(*deserialize<offset::vector<std::uint64_t>, MODE>(b) == v);

  // One changed bit in the last block is noticed.
  b.data()[b.size() - 1U] ^= 1U;
  CHECK_THROWS(deserialize<offset::vector<std::uint64_t>, MODE>(b));
}

// Reading starts at the beginning of the file every time, also after writing
// and after computing a checksum (which reads the file to the end).
TEST_CASE("file content can be read several times") {
  constexpr auto const FILENAME = "file_content.bin";
  auto const str = [](cista::buffer const& b) {
    return std::string{reinterpret_cast<char const*>(b.data()), b.size()};
  };

  {
    auto f = file{FILENAME, "w+"};
    f.write("hello", 5U, 1U);
    CHECK(str(f.content()) == "hello");
    f.write(" world", 6U, 1U);
    CHECK(str(f.content()) == "hello world");
  }

  {
    auto f = file{FILENAME, "r"};
    CHECK(str(f.content()) == "hello world");
    CHECK(str(f.content()) == "hello world");
    f.checksum();
    CHECK(str(f.content()) == "hello world");
  }

  CHECK(std::remove(FILENAME) == 0);
}

// The assignment closes the old file: its (buffered) content is written and it
// can be removed (Windows: only if it is not open anymore).
TEST_CASE("file move assignment closes the old file") {
  constexpr auto const A = "file_move_assign_a.bin";
  constexpr auto const B = "file_move_assign_b.bin";

  {
    auto f = file{A, "w+"};
    f.write("hello", 5U, 1U);
    f = file{B, "w+"};
    CHECK(file{A, "r"}.size() == 5U);
    CHECK(std::remove(A) == 0);

    // Moving a file to itself keeps it open.
    auto& same = f;
    f = std::move(same);
    f.write("abc", 3U, 1U);
  }

  CHECK(file{B, "r"}.size() == 3U);
  CHECK(std::remove(B) == 0);
}

// Every write to /dev/full fails like on a full disk. The few bytes of this
// value are only collected in memory first (by the C library). So the error
// occurs when they are written to the file at the end.
#ifdef __linux__
TEST_CASE("file save to a full disk") {
  struct test {
    int a_ = 1;
    int b_ = 2;
  } t;

  auto f = file{"/dev/full", "w+"};
  CHECK_THROWS(cista::serialize(f, t));
}
#endif
