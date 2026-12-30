#include <cstdint>
#include <queue>
#include <set>
#include <string>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/hash_map.h"
#include "cista/containers/pair.h"
#include "cista/containers/string.h"
#include "cista/containers/vector.h"
#include "cista/reflection/comparable.h"
#endif

namespace data = cista::raw;

struct hash_override {
  cista::hash_t hash() const { return i_; }
  unsigned i_;
};

struct std_hash_key {
  explicit std_hash_key(unsigned i) : i_{i} {}
  unsigned i_;
};

struct key {
  int i_;
  data::string s_;
};

namespace std {
template <>
class hash<std_hash_key> {
public:
  size_t operator()(std_hash_key const& s) const { return s.i_; }
};
}  // namespace std

struct my_type {
  CISTA_COMPARABLE()
  int code_{};
  std::string text_;
  std::string type_;
};

TEST_CASE("hashing std::string member") {
  my_type k{3, std::string{"4321"}, std::string{"1234"}};
  CHECK(cista::hashing<my_type>{}(k) ==
        cista::hash(std::string{"1234"},
                    cista::hash(std::string{"4321"},
                                cista::hash_combine(cista::BASE_HASH, 3))));
}

TEST_CASE("hash() override") {
  hash_override k{7};
  CHECK(cista::hashing<hash_override>{}(k) ==
        cista::hash_combine(cista::BASE_HASH, 7));
}

TEST_CASE("automatic hash validation") {
  key k{3U, data::string{"1234"}};
  CHECK(cista::hashing<key>{}(k) ==
        cista::hash(data::string{"1234"},
                    cista::hash_combine(cista::BASE_HASH, 3U)));
}

TEST_CASE("automatic hashing and equality check") {
  data::hash_map<data::vector<key>, int> m{
      {data::vector<key>{{-2, std::to_string(-2)},
                         {-1, std::to_string(-1)},
                         {0, std::to_string(0)}},
       1},
      {data::vector<key>{{-1, std::to_string(-1)},
                         {0, std::to_string(0)},
                         {1, std::to_string(1)}},
       2}};

  for (auto i = 0; i <= 100; ++i) {
    m.emplace(data::vector<key>{{i, std::to_string(i)},
                                {i + 1, std::to_string(i + 1)},
                                {i + 2, std::to_string(i + 2)}},
              i + 3);
  }

  CHECK(m.size() == 103);
  CHECK(m[{{100, std::to_string(100)},
           {101, std::to_string(101)},
           {102, std::to_string(102)}}] == 103);
  CHECK(m.at({{100, std::to_string(100)},
              {101, std::to_string(101)},
              {102, std::to_string(102)}}) == 103);
  for (auto const& [k, v] : m) {
    CHECK(k.size() == 3U);
    CHECK(k.at(0).i_ == k.at(0).i_);
    CHECK(k.at(0).i_ == std::stoi(k.at(0).s_.str()));
    CHECK(k.at(1).i_ == k.at(1).i_);
    CHECK(k.at(1).i_ == std::stoi(k.at(1).s_.str()));
    CHECK(k.at(2).i_ == k.at(2).i_);
    CHECK(k.at(2).i_ == std::stoi(k.at(2).s_.str()));
    CHECK(k.at(0).i_ == v - 3);
  }
}

// A char array is compared with a string up to its first '\0': it has to hash
// like that string, or a lookup with it finds nothing.
TEST_CASE("a char array hashes like the string that it holds") {
  auto const expected = cista::hashing<data::string>{}(data::string{"abc"});
  CHECK(cista::hashing<char const[4]>{}("abc") == expected);

  char buffer[16] = "abc";  // with room to spare
  CHECK(cista::hashing<char[16]>{}(buffer) == expected);

  char const full[3] = {'a', 'b', 'c'};  // no '\0': all of it
  CHECK(cista::hashing<char const[3]>{}(full) == expected);

  char const empty[8] = "";
  CHECK(cista::hashing<char const[8]>{}(empty) ==
        cista::hashing<data::string>{}(data::string{""}));

  auto m = data::hash_map<data::string, int>{};
  m[data::string{"abc"}] = 1;
  m[data::string{""}] = 2;
  CHECK(m.find("abc") != m.end());
  CHECK(m.find(buffer) != m.end());
  CHECK(m.find("") != m.end());
  CHECK(m.find(empty) != m.end());
  buffer[2] = 'x';
  CHECK(m.find(buffer) == m.end());
}

#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS

// The same for a char array that is a member (the C++26 backends read C-array
// members).
struct with_name {
  char name_[16];
};

TEST_CASE("a char array member hashes like the array itself") {
  auto const x = with_name{"abc"};
  CHECK(cista::hashing<with_name>{}(x) == cista::hashing<char[16]>{}(x.name_));
  CHECK(cista::hashing<with_name>{}(x) ==
        cista::hashing<data::string>{}(data::string{"abc"}));
}

#endif

TEST_CASE("pair hash uses the full 64bit hash on every platform") {
  auto const first = cista::hashing<std::int32_t>{}(1);
  auto const expected = cista::hashing<std::int64_t>{}(2, first);
  CHECK(cista::hashing<cista::pair<std::int32_t, std::int64_t>>{}(
            cista::pair<std::int32_t, std::int64_t>{1, 2}) == expected);
  CHECK(cista::hashing<std::pair<std::int32_t, std::int64_t>>{}(
            std::pair<std::int32_t, std::int64_t>{1, 2}) == expected);
}
