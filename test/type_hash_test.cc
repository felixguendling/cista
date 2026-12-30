#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/unique_ptr.h"
#include "cista/containers/vector.h"
#include "cista/serialization.h"
#include "cista/type_hash/type_hash.h"
#endif

namespace hash_test {
struct s1 {
  int i;
  struct {
    int j;
  } k;
};

struct s2 {
  struct {
    int i;
  } j;
  int k;
};
}  // namespace hash_test

namespace data = cista::offset;

namespace rec_hash_test {

struct B;
struct C;

struct A {
  data::unique_ptr<B> m1_;
  B const* m2_;
};

struct B {
  B const* m1_;
  A const* m2_;
  C const* m3_;
};

struct C {
  A const* m1_;
};

};  // namespace rec_hash_test

TEST_CASE("hash int struct != int") {
  CHECK(cista::type_hash<hash_test::s1>() != cista::type_hash<hash_test::s2>());
}

TEST_CASE("hash test struct field order") {
  auto const is32 = sizeof(cista::offset_t) == 4U;
  CHECK((is32 ? 2696068561548734112ULL : 8536315465132242898ULL) ==
        cista::type_hash<hash_test::s1>());
  CHECK((is32 ? 2497505724321670469ULL : 8775623280686082989ULL) ==
        cista::type_hash<hash_test::s2>());
}

TEST_CASE("recursive type hash does work") {
  CHECK((sizeof(cista::offset_t) == 4U ? 12109385849585862041ULL
                                       : 16672469778545700960ULL) ==
        cista::type_hash<rec_hash_test::A>());
}

// The key type of a vector_map is also the type of its size. So maps with keys
// of 1, 4 and 8 bytes have a different layout and need different hashes.
TEST_CASE("static type hash of a vector depends on its size type") {
  using map8 = data::vector_map<std::uint8_t, int>;
  using map32 = data::vector_map<std::uint32_t, int>;
  using map64 = data::vector_map<std::uint64_t, int>;

  CHECK(cista::static_type_hash<map8>() != cista::static_type_hash<map32>());
  CHECK(cista::static_type_hash<map8>() != cista::static_type_hash<map64>());
  CHECK(cista::static_type_hash<map32>() != cista::static_type_hash<map64>());

  // A strong key has the layout of its base type, and a vector has 4 byte
  // sizes.
  using strong_key = cista::strong<std::uint32_t, struct strong_key_>;
  CHECK(cista::static_type_hash<data::vector_map<strong_key, int>>() ==
        cista::static_type_hash<map32>());
  CHECK(cista::static_type_hash<data::vector<int>>() ==
        cista::static_type_hash<map32>());

  // 300 entries saved with 4 byte sizes can't be loaded with 1 byte sizes (the
  // size would be 300 % 256 = 44).
  constexpr auto const kMode = cista::mode::WITH_STATIC_VERSION;
  auto m = map32{};
  m.resize(300U);
  auto buf = cista::serialize<kMode>(m);
  CHECK_THROWS((cista::deserialize<map8, kMode>(buf)));
  CHECK(cista::deserialize<map32, kMode>(buf)->size() == 300U);
}
