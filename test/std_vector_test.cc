#include <cstring>
#include <limits>
#include <vector>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/serialization.h"
#endif

namespace data = cista::raw;

namespace std {

template <typename Ctx, typename T>
inline void serialize(Ctx& c, std::vector<T> const* origin,
                      cista::offset_t const offset) {
  static_assert(sizeof(std::vector<T>) >=
                sizeof(cista::offset_t) + sizeof(std::size_t));

  auto const start = origin->empty()
                         ? cista::NULLPTR_OFFSET
                         : c.write(origin->data(), origin->size() * sizeof(T),
                                   std::alignment_of_v<T>);

  c.write(offset, start);
  c.write(offset + static_cast<cista::offset_t>(sizeof(cista::offset_t)),
          origin->size());

  for (auto i = 0u; i < origin->size(); ++i) {
    cista::serialize(
        c, &(*origin)[i],
        start + static_cast<cista::offset_t>(i * cista::serialized_size<T>()));
  }
}

template <typename Ctx, typename T>
inline void deserialize(Ctx const& c, std::vector<T>* el) {
  auto const data =
      reinterpret_cast<T*>(c.from_ + *reinterpret_cast<cista::offset_t*>(el));
  auto const size = *reinterpret_cast<std::size_t*>(
      reinterpret_cast<uint8_t*>(el) + sizeof(cista::offset_t));

  // cista::deserialize only checks what it reads or writes itself. For plain
  // elements like int64_t, this is nothing: check the complete range here.
  if (size != 0U) {
    c.check_ptr(data, cista::checked_multiplication(size, sizeof(T)));
  }

  for (auto it = data; it != data + size; ++it) {
    cista::deserialize(c, it);
  }

  auto& vec = *new (static_cast<void*>(el)) std::vector<T>();

  if (size != 0 && data != nullptr) {
    vec.insert(begin(vec), std::make_move_iterator(data),
               std::make_move_iterator(data + size));
  }
}

template <typename T>
cista::hash_t type_hash(std::vector<T> const&, cista::hash_t h) {
  h = cista::hash_combine(h, cista::type_hash<std::vector<T>>());
  return cista::type_hash(T{}, h);
}

}  // namespace std

#ifndef CISTA_TEST_NO_RAW_SERIALIZATION
TEST_CASE("vector test") {
  using serialize_me = std::vector<data::vector<std::vector<int64_t>>>;

  cista::byte_buf buf;

  {
    serialize_me obj(3);
    obj[0].emplace_back(std::vector<int64_t>({1, 2, 3}));
    obj[0].emplace_back(std::vector<int64_t>({2, 3, 4}));
    obj[0].emplace_back(std::vector<int64_t>({3, 4, 5}));
    obj[1].emplace_back(std::vector<int64_t>({4, 5, 6}));
    obj[1].emplace_back(std::vector<int64_t>({5, 6, 7}));
    obj[2].emplace_back(std::vector<int64_t>({6, 7, 8}));
    buf = serialize(obj);
  }  // EOL obj

  auto const& serialized = *cista::unchecked_deserialize<serialize_me>(buf);
  CHECK(serialized[0][0][0] == 1);
  CHECK(serialized[0][1][0] == 2);
  CHECK(serialized[0][2][0] == 3);
  CHECK(serialized[1][0][0] == 4);
  CHECK(serialized[1][1][0] == 5);
  CHECK(serialized[2][0][0] == 6);

  for (auto& v1 : serialized) {
    for (auto& v2 : v1) {
      v2.~vector();
    }
  }
  serialized.~vector();
}
#endif

TEST_CASE("vector tuple test") {
  namespace data = cista::offset;

  using T =
      cista::tuple<data::string, data::vector<char>,
                   data::vector<data::vector<char>>, std::vector<char>, double>;

  auto buf = cista::byte_buf{};
  {
    auto const value = T{
        {"Hello, World!"},
        {'w', 'h', 'a', 't', '?'},
        {{'a'}, {'v', 'a', 'l', 'u', 'e'}},
        {'w', 'h', 'a', 't', '?'},
        3.14,
    };
    buf = cista::serialize(value);
  }

  auto tuple = cista::deserialize<T>(buf);
  CHECK_EQ(0, std::strncmp("what?", cista::get<3>(*tuple).data(), 5));

  using X = std::vector<char>;
  cista::get<3>(*tuple).~X();
}

// cista doesn't know std::vector, it is only saved and loaded by the two
// functions above. It can contain itself without declaring this anywhere.
TEST_CASE("std::vector that contains itself") {
  struct tree {
    std::uint32_t value_;
    std::vector<tree> children_;
  };

  // 1 -> (2 -> (3), 4)
  auto buf = cista::byte_buf{};
  {
    auto const value = tree{1U, {tree{2U, {tree{3U, {}}}}, tree{4U, {}}}};
    buf = cista::serialize(value);
  }

  auto* const t = cista::deserialize<tree>(buf);
  CHECK(t->value_ == 1U);
  REQUIRE(t->children_.size() == 2U);
  CHECK(t->children_[0].value_ == 2U);
  REQUIRE(t->children_[0].children_.size() == 1U);
  CHECK(t->children_[0].children_[0].value_ == 3U);
  CHECK(t->children_[1].value_ == 4U);
  CHECK(t->children_[1].children_.empty());
  t->~tree();
}

TEST_CASE("std::vector with corrupt size is rejected") {
  using T = std::vector<std::int64_t>;

  auto buf = cista::byte_buf{};
  {
    auto const value = T{1, 2, 3};
    buf = cista::serialize(value);
  }

  // The size is stored behind the offset to the first element.
  auto const with_size = [&](std::size_t const size) {
    auto copy = buf;
    std::memcpy(&copy[sizeof(cista::offset_t)], &size, sizeof(size));
    return copy;
  };

  // Correct size: accepted, all values are preserved.
  auto valid = with_size(3U);
  auto* const vec = cista::deserialize<T>(valid);
  CHECK((*vec == T{1, 2, 3}));
  vec->~T();

  // One element more than there is in the buffer: rejected.
  auto too_long = with_size(4U);
  CHECK_THROWS(cista::deserialize<T>(too_long));

  // The size in bytes does not fit into std::size_t: rejected.
  auto overflow = with_size(std::numeric_limits<std::size_t>::max());
  CHECK_THROWS(cista::deserialize<T>(overflow));
}
