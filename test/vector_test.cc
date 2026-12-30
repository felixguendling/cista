#include <cstdint>
#include <algorithm>
#include <any>
#include <array>
#include <iterator>
#include <list>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/string.h"
#include "cista/containers/vector.h"
#include "cista/equal_to.h"
#include "cista/is_iterable.h"
#include "cista/reflection/printable.h"
#include "cista/serialization.h"
#include "cista/type_hash/type_name.h"
#include "cista/verify.h"
#endif

TEST_CASE("insert begin test") {
  using cista::raw::vector;

  auto v = vector<int>{1, 2, 3};
  v.insert(begin(v), 0);

  CHECK(v == vector<int>{0, 1, 2, 3});
}

TEST_CASE("insert end test") {
  using cista::raw::vector;

  auto v = vector<int>{1, 2, 3};
  v.insert(end(v), 4);

  CHECK(v == vector<int>{1, 2, 3, 4});
}

TEST_CASE("insert middle test") {
  using cista::raw::vector;

  auto v = vector<int>{1, 2, 3};
  v.insert(begin(v) + 1, 4);

  CHECK(v == vector<int>{1, 4, 2, 3});
}

TEST_CASE("range insert begin test") {
  using cista::raw::vector;

  auto v = vector<int>{1, 2, 3};
  auto const w = vector<int>{8, 9};
  v.insert(begin(v), begin(w), end(w));

  CHECK(v == vector<int>{8, 9, 1, 2, 3});
}

TEST_CASE("range insert end test") {
  using cista::raw::vector;

  auto v = vector<int>{1, 2, 3};
  auto const w = vector<int>{8, 9};
  v.insert(end(v), begin(w), end(w));

  CHECK(v == vector<int>{1, 2, 3, 8, 9});
}

TEST_CASE("range insert middle test") {
  using cista::raw::vector;

  auto v = vector<int>{1, 2, 3};
  auto const w = vector<int>{8, 9};
  v.insert(begin(v) + 1, begin(w), end(w));

  CHECK(v == vector<int>{1, 8, 9, 2, 3});
}

TEST_CASE("range insert nothing") {
  using cista::raw::vector;

  auto v = vector<int>{1, 2, 3};
  auto const w = vector<int>{};
  v.insert(begin(v) + 1, begin(w), end(w));

  CHECK(v == vector<int>{1, 2, 3});
}

struct move_only_int {
  explicit move_only_int(int i) : i_{i} {}
  move_only_int(move_only_int const&) = delete;
  move_only_int(move_only_int&& o) = default;
  move_only_int& operator=(move_only_int const&) = delete;
  move_only_int& operator=(move_only_int&& o) = default;
  ~move_only_int() = default;

  friend bool operator==(move_only_int const& lhs, move_only_int const& rhs) {
    return lhs.i_ == rhs.i_;
  }

  friend std::ostream& operator<<(std::ostream& out, move_only_int const& e) {
    out << e.i_;
    return out;
  }

  int i_;
};

cista::raw::vector<move_only_int> make_move_only_int_vector(
    std::initializer_list<int> init) {
  cista::raw::vector<move_only_int> v;
  for (auto i : init) {
    v.emplace_back(i);
  }
  return v;
}

TEST_CASE("range insert and set give the same elements as std::vector") {
  // Ranges with the same trivially copyable type are copied as one block, all
  // others element by element.
  auto const check = [](auto const& source) {
    auto v = cista::offset::vector<int>{};
    auto expected = std::vector<int>{};

    // Insert at the beginning (0), in the middle (1) and at the end (2). The
    // vector grows several times, but not in every round. So, elements are
    // inserted into new and into existing memory.
    for (auto round = 0; round != 30; ++round) {
      auto const pos = round % 3 * static_cast<int>(expected.size()) / 2;
      auto const it = v.insert(begin(v) + pos, begin(source), end(source));
      expected.insert(begin(expected) + pos, begin(source), end(source));

      CHECK(it == begin(v) + pos);
      REQUIRE(v.size() == expected.size());
      CHECK(std::equal(begin(v), end(v), begin(expected)));
    }

    // Replaces all existing elements.
    v.set(begin(source), end(source));
    REQUIRE(v.size() == source.size());
    CHECK(std::equal(begin(v), end(v), begin(source)));
  };

  check(std::vector<int>{1, 2, 3});  // One block of memory.
  check(std::list<int>{4, 5, 6});  // Same type, but not one block of memory.
  check(std::vector<short>{7, 8, 9});  // Has to be converted to int.
  check(std::vector<int>{});
}

TEST_CASE("resize initializes elements in memory that was used before") {
  auto v = cista::offset::vector<int>{};
  v.resize(100U, 7);

  // The memory of the elements 10 to 99 still contains 7.
  v.resize(10U);
  v.resize(100U);
  CHECK(std::count(begin(v), begin(v) + 10, 7) == 10);
  CHECK(std::count(begin(v) + 10, end(v), 0) == 90);

  v.resize(10U);
  v.resize(100U, 5);
  CHECK(std::count(begin(v), begin(v) + 10, 7) == 10);
  CHECK(std::count(begin(v) + 10, end(v), 5) == 90);

  // Default values of members are kept.
  struct value {
    int a_{3};
  };
  auto values = cista::offset::vector<value>{};
  values.resize(4U);
  CHECK(std::all_of(begin(values), end(values),
                    [](value const& x) { return x.a_ == 3; }));
}

TEST_CASE("range insert middle move only test") {
  auto v = make_move_only_int_vector({1, 2, 3});
  auto w = make_move_only_int_vector({8, 9});

  v.insert(begin(v) + 1, std::make_move_iterator(begin(w)),
           std::make_move_iterator(end(w)));

  CHECK(v == make_move_only_int_vector({1, 8, 9, 2, 3}));
}

struct input_iterator {
  using iterator_category = std::input_iterator_tag;
  using value_type = move_only_int;
  using difference_type = int;
  using pointer = move_only_int*;
  using reference = move_only_int&;

  explicit input_iterator(int i) : i_{i}, consumed_{std::make_shared<int>(i)} {}

  input_iterator& operator++() {
    cista::verify(i_ == *consumed_, "input_iterator: iterate a stale copy");
    *consumed_ = ++i_;
    return *this;
  }

  move_only_int operator*() const {
    cista::verify(i_ == *consumed_, "input_iterator: dereference a stale copy");
    return move_only_int{i_};
  }

  friend bool operator==(input_iterator const& lhs, input_iterator const& rhs) {
    return lhs.i_ == rhs.i_;
  }

  int i_;
  std::shared_ptr<int> consumed_;
};

TEST_CASE("input iterator works") {
  input_iterator a{42};
  auto cpy = a;
  ++a;
  REQUIRE_THROWS(++cpy);
  REQUIRE_THROWS(*cpy);
}

TEST_CASE("range insert input_iterator begin test") {
  auto v = make_move_only_int_vector({1, 2, 3});
  v.insert(begin(v), input_iterator{8}, input_iterator{10});

  CHECK(v == make_move_only_int_vector({8, 9, 1, 2, 3}));
}

TEST_CASE("range insert input_iterator end test") {
  auto v = make_move_only_int_vector({1, 2, 3});
  v.insert(end(v), input_iterator{8}, input_iterator{10});

  CHECK(v == make_move_only_int_vector({1, 2, 3, 8, 9}));
}

TEST_CASE("range insert input_iterator middle test") {
  auto v = make_move_only_int_vector({1, 2, 3});
  v.insert(begin(v) + 1, input_iterator{8}, input_iterator{10});

  CHECK(v == make_move_only_int_vector({1, 8, 9, 2, 3}));
}

TEST_CASE("range insert input_iterator nothing") {
  auto v = make_move_only_int_vector({1, 2, 3});
  v.insert(begin(v) + 1, input_iterator{0}, input_iterator{0});

  CHECK(v == make_move_only_int_vector({1, 2, 3}));
}

TEST_CASE("add an element of the vector itself on growth") {
  using cista::offset::string;
  using cista::offset::vector;

  static constexpr auto const STR = "a string that is stored on the heap";

  auto const make = []() {
    auto v = vector<string>{};
    v.emplace_back(STR);
    v.emplace_back("b");
    REQUIRE(v.size() == v.allocated_size_);
    return v;
  };

  SUBCASE("push_back") {
    auto v = make();
    v.push_back(v[0]);
    CHECK(v == vector<string>{string{STR}, string{"b"}, string{STR}});
  }

  SUBCASE("push_back move") {
    auto v = make();
    v.push_back(std::move(v[0]));
    CHECK(v.size() == 3U);
    CHECK(v[2] == STR);
  }

  SUBCASE("emplace_back") {
    auto v = make();
    v.emplace_back(v[0]);
    CHECK(v == vector<string>{string{STR}, string{"b"}, string{STR}});
  }

  SUBCASE("insert") {
    auto v = make();
    v.insert(begin(v) + 1, v[0]);
    CHECK(v == vector<string>{string{STR}, string{STR}, string{"b"}});
  }

  SUBCASE("insert count") {
    auto v = make();
    v.insert(begin(v) + 1, 2U, v[0]);
    CHECK(v ==
          vector<string>{string{STR}, string{STR}, string{STR}, string{"b"}});
  }
}

TEST_CASE("insert count destroys new elements if a copy throws") {
  struct value {
    explicit value(int& copies) : copies_{&copies} {}
    value(value const& o) : copies_{o.copies_}, data_{o.data_} {
      if (++*copies_ == 3) {
        throw std::runtime_error{"copy"};
      }
    }
    value(value&&) = default;
    value& operator=(value const&) = default;
    value& operator=(value&&) = default;
    int* copies_;
    std::shared_ptr<int> data_{std::make_shared<int>(1)};
  };

  for (auto const capacity : {1U, 8U}) {
    auto copies = 0;
    auto v = cista::raw::vector<value>{};
    v.reserve(capacity);
    v.emplace_back(copies);
    CHECK_THROWS(v.insert(v.begin(), 4U, v[0]));
    CHECK(v.size() == 1U);
    CHECK(v[0].data_.use_count() == 1);
  }
}

TEST_CASE("push_back beyond the size_type limit throws") {
  auto v = cista::raw::vector_map<std::uint8_t, int>{};
  for (auto i = 0; i != 255; ++i) {
    v.push_back(i);
  }
  CHECK_THROWS(v.push_back(255));
  CHECK_THROWS(v.emplace_back(255));
  CHECK_THROWS(v.insert(v.begin(), 255));
  CHECK_THROWS(v.insert(v.begin(), std::uint8_t{1U}, 255));
  CHECK(v.size() == 255U);
  CHECK(v.back() == 254);
}

TEST_CASE("range insert beyond the size_type limit throws") {
  // std::uint8_t as size type: at most 255 elements.
  using vec = cista::raw::vector_map<std::uint8_t, int>;

  auto const make = [](int const size) {
    auto v = vec{};
    for (auto i = 0; i != size; ++i) {
      v.push_back(i);
    }
    return v;
  };

  SUBCASE("forward iterator") {
    // 254 + 2 = 256 wraps around to 0: has to throw instead of writing behind
    // the allocated memory and leaves the vector unchanged.
    auto v = make(254);
    auto const two = std::vector<int>{1, 2};
    CHECK_THROWS(v.insert(v.begin(), two.begin(), two.end()));
    CHECK(v == make(254));

    // 300 does not fit into std::uint8_t itself (300 % 256 = 44, 10 + 44 would
    // fit): the number of new elements has to be checked before the cast.
    auto small = make(10);
    auto const many = std::vector<int>(300U, 7);
    CHECK_THROWS(small.insert(small.end(), many.begin(), many.end()));
    CHECK(small == make(10));

    // Exactly 255 elements still fit.
    auto const one = std::vector<int>{254};
    v.insert(v.end(), one.begin(), one.end());
    CHECK(v == make(255));
  }

  SUBCASE("input iterator") {
    // The number of new elements is not known in advance: the element that does
    // not fit anymore throws.
    auto v = make(255);
    auto in = std::istringstream{"1 2"};
    CHECK_THROWS(v.insert(v.end(), std::istream_iterator<int>{in},
                          std::istream_iterator<int>{}));
    CHECK(v == make(255));

    // Exactly 255 elements still fit.
    auto fits = make(254);
    auto in_fits = std::istringstream{"254"};
    fits.insert(fits.end(), std::istream_iterator<int>{in_fits},
                std::istream_iterator<int>{});
    CHECK(fits == make(255));
  }
}

TEST_CASE("erase duplicates") {
  using cista::raw::vector;

  auto v = vector<int>{3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 9};
  std::sort(begin(v), end(v));
  v.erase(std::unique(begin(v), end(v)), end(v));

  CHECK(v == vector<int>{1, 2, 3, 4, 5, 6, 9});
}

TEST_CASE("iterable comparison") {
  std::vector<int> std_v{1, 2, 3};
  cista::raw::vector<int> cista_v{1, 2, 3};
  std::set<int> std_s{1, 2, 3};
  CHECK(cista::equal_to<decltype(std_v)>{}(std_v, cista_v));
  CHECK(cista::equal_to<decltype(std_s)>{}(std_s, cista_v));
}

TEST_CASE("offset vector reallocation keeps nested offset containers valid") {
  struct item {
    cista::offset::string name_;
    cista::offset::vector<uint32_t> values_;
  };

  cista::offset::vector<item> items;
  items.reserve(1U);

  auto& first = items.emplace_back();
  first.name_ = "first item name that is longer than short string storage";
  first.values_ = cista::offset::vector<uint32_t>{1U, 2U, 3U};

  auto const* name_data = first.name_.data();
  auto const* values_data = first.values_.data();

  auto& second = items.emplace_back();
  second.name_ = "second item name that is longer than short string storage";
  second.values_ = cista::offset::vector<uint32_t>{4U, 5U, 6U};

  CHECK(items[0].name_.view() ==
        "first item name that is longer than short string storage");
  CHECK(items[0].name_.data() == name_data);
  CHECK(items[0].values_.data() == values_data);
  CHECK(items[0].values_.size() == 3U);
  CHECK(items[0].values_[0] == 1U);
  CHECK(items[0].values_[1] == 2U);
  CHECK(items[0].values_[2] == 3U);

  CHECK(items[1].name_.view() ==
        "second item name that is longer than short string storage");
  CHECK(items[1].values_.size() == 3U);
  CHECK(items[1].values_[0] == 4U);
  CHECK(items[1].values_[1] == 5U);
  CHECK(items[1].values_[2] == 6U);
}

TEST_CASE("offset vector move preserves non owning source") {
  uint32_t storage[] = {1U, 2U, 3U};

  cista::offset::vector<uint32_t> view;
  view.el_ = storage;
  view.used_size_ = 3U;
  view.allocated_size_ = 3U;
  view.self_allocated_ = false;

  auto moved = std::move(view);

  CHECK(view.data() == storage);
  CHECK(view.size() == 3U);
  CHECK(moved.data() == storage);
  CHECK(moved.size() == 3U);
  CHECK(moved[0] == 1U);
  CHECK(moved[1] == 2U);
  CHECK(moved[2] == 3U);
}

TEST_CASE("serialize into a reserved buffer") {
  // 100 integers, saved into a buffer that has enough memory from the start.
  auto v = cista::offset::vector<std::uint64_t>{};
  v.resize(100U, 7U);
  auto const expected = cista::serialize(v);

  auto buf = cista::buf{};
  buf.reserve(expected.size());
  auto const* const memory = buf.buf_.data();
  cista::serialize(buf, v);

  // Reserved memory is not content: the data starts at the beginning, exactly
  // as without reserve.
  CHECK(buf.buf_ == expected);

  // The buffer did not have to grow, so its memory is still the same.
  CHECK(buf.buf_.data() == memory);
}

#ifndef CISTA_TEST_NO_RAW_SERIALIZATION
TEST_CASE("to_vec") {
  namespace data = cista::raw;

  cista::buf<std::vector<uint8_t>> buf;
  for (auto i = 0U; i != 3; ++i) {  // Serialize.
    buf.reset();

    auto const v = std::vector<double>({1.0, 2.0});
    auto o = data::to_vec(v);
    CHECK(o == data::to_vec(v, [](auto&& e) { return e; }));
    CHECK(o == data::to_vec(begin(v), end(v), [](auto&& e) { return e; }));
    cista::serialize(buf, o);
  }

  // Deserialize.
  std::string s{reinterpret_cast<char*>(&buf.buf_[0]), buf.buf_.size()};
  auto const& deserialized =
      *cista::deserialize<data::vector<double>>(&s[0], &s[0] + s.size());
  REQUIRE(deserialized.size() == 2);
  CHECK(deserialized[0] == 1.0);
  CHECK(deserialized[1] == 2.0);
}

TEST_CASE("to_indexed_vec") {
  namespace data = cista::raw;

  std::vector<unsigned char> buf;
  {  // Serialize.
    auto const v = std::vector<double>({1.0, 2.0});
    auto o = data::to_indexed_vec(v);
    CHECK(o == data::to_indexed_vec(v, [](auto&& e) { return e; }));
    CHECK(o ==
          data::to_indexed_vec(begin(v), end(v), [](auto&& e) { return e; }));
    buf = cista::serialize(o);
  }

  // Deserialize.
  auto const& deserialized =
      *cista::deserialize<data::indexed_vector<double>>(buf);
  REQUIRE(deserialized.size() == 2);
  CHECK(deserialized[0] == 1.0);
  CHECK(deserialized[1] == 2.0);
}
#endif

TEST_CASE("complex_type_insert") {
  namespace data = cista::raw;

  auto v = data::vector<data::vector<data::string>>{
      {"abc", "def", "longlonglonglonglonglonglonglonglonglonglongstring"},
      {"uvw", "xyz", "longlonglonglonglonglonglonglonglonglonglongstring"}};
  auto u = v;
  for (int i = 0; i < 10; ++i) {
    auto const v_copy = v;
    v.insert(begin(v), begin(u), end(u));
    u.insert(begin(u), begin(v_copy), end(v_copy));
  }
  REQUIRE(u.size() == v.size());
  REQUIRE(u.size() == 2048);
}

#ifndef CISTA_TEST_NO_RAW_SERIALIZATION
TEST_CASE("erase then serialize") {
  using cista::raw::vector;

  std::vector<uint8_t> buf;
  {
    auto v = vector<int>{3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 9};
    v.erase(std::remove_if(begin(v), end(v), [](auto&& i) { return i > 5; }),
            end(v));

    buf = cista::serialize(v);
  }

  auto deserialized = cista::deserialize<vector<int>>(buf);

  CHECK(*deserialized == vector<int>{3, 1, 4, 1, 5, 2, 5, 3, 5});
}

TEST_CASE("erase until empty then serialize") {
  using cista::raw::vector;

  std::vector<uint8_t> buf;

  {
    auto v = vector<int>{3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 9};
    v.erase(std::remove_if(begin(v), end(v), [](auto&& i) { return i != 10; }),
            end(v));

    buf = cista::serialize(v);
  }

  auto deserialized = cista::deserialize<vector<int>>(buf);

  CHECK(*deserialized == vector<int>{});
}
#endif

TEST_CASE("erase loop") {
  using cista::raw::vector;

  vector<int> uut{1, 2, 3};
  std::vector<int> ref{1, 2, 3};

  auto const verify_equality = [&]() {
    REQUIRE(ref.size() == uut.size());
    for (auto i = 0U; i != ref.size(); ++i) {
      CHECK(ref[i] == uut[i]);
    }
  };

  auto uut_it = uut.begin();
  auto ref_it = ref.begin();
  while (!ref.empty()) {
    uut_it = uut.erase(uut_it);
    ref_it = ref.erase(ref_it);
    if (ref_it != end(ref)) {
      REQUIRE(uut_it != end(uut));
      CHECK(*ref_it == *uut_it);
    }
    verify_equality();
  }
}

#ifndef CISTA_TEST_NO_RAW_SERIALIZATION
TEST_CASE("free self allocated deserialized vector") {
  using cista::raw::vector;

  auto original = vector<int>{1, 2, 3};
  auto buf = cista::serialize(original);
  auto* deserialized = cista::deserialize<vector<int>>(buf);

  CHECK(deserialized->data() != nullptr);
  CHECK(deserialized->size() == 3U);

  deserialized->push_back(4);

  CHECK(deserialized->data() != nullptr);
  CHECK(deserialized->size() == 4U);

  cista::free_self_allocated(deserialized);

  CHECK(deserialized->data() == nullptr);
  CHECK(deserialized->size() == 0U);
}
#endif

namespace {
int resize_test_live = 0;
struct resize_test_counted {
  resize_test_counted() { ++resize_test_live; }
  resize_test_counted(resize_test_counted const&) { ++resize_test_live; }
  resize_test_counted(resize_test_counted&&) noexcept { ++resize_test_live; }
  resize_test_counted& operator=(resize_test_counted const&) = default;
  resize_test_counted& operator=(resize_test_counted&&) noexcept = default;
  ~resize_test_counted() { --resize_test_live; }
};
}  // namespace

TEST_CASE("resize to a smaller size destroys the removed elements") {
  resize_test_live = 0;
  {
    cista::raw::vector<resize_test_counted> v;
    v.resize(10);
    CHECK(resize_test_live == 10);

    v.resize(3);
    CHECK(v.size() == 3);
    CHECK(resize_test_live == 3);

    v.resize(1, resize_test_counted{});
    CHECK(v.size() == 1);
    CHECK(resize_test_live == 1);

    v.resize(4);
    CHECK(v.size() == 4);
    CHECK(resize_test_live == 4);
  }
  CHECK(resize_test_live == 0);
}

TEST_CASE("insert and erase return the same position as std::vector") {
  auto const check = [](auto&& fn) {
    auto uut = cista::raw::vector<int>{1, 2, 3, 4, 5};
    auto ref = std::vector<int>{1, 2, 3, 4, 5};
    auto const uut_it = fn(uut);
    auto const ref_it = fn(ref);
    CHECK(std::distance(uut.begin(), uut_it) ==
          std::distance(ref.begin(), ref_it));
    CHECK(std::equal(uut.begin(), uut.end(), ref.begin(), ref.end()));
  };

  check([](auto& v) { return v.insert(v.begin() + 1, 9); });
  check([](auto& v) { return v.insert(v.end(), 9); });
  check([](auto& v) { return v.insert(v.begin() + 1, 3U, 9); });
  check([](auto& v) { return v.insert(v.begin() + 1, 0U, 9); });
  check([](auto& v) {
    auto in = std::istringstream{"7 8 9"};
    return v.insert(v.begin() + 1, std::istream_iterator<int>{in},
                    std::istream_iterator<int>{});
  });
  check([](auto& v) { return v.erase(v.begin() + 1, v.begin() + 3); });
  check([](auto& v) { return v.erase(v.begin() + 1, v.begin() + 1); });
  check([](auto& v) { return v.erase(v.begin() + 3, v.end()); });
}

TEST_CASE("copy and move an array of vectors") {
  // 32bit MSVC copies/moves larger arrays through a helper that calls the
  // copy/move constructor with a single argument.
  using vec = cista::offset::vector<int>;

  std::array<vec, 21U> a;
  a[3].push_back(1);
  a[20].push_back(2);

  auto const copy = a;
  CHECK(copy[3].size() == 1U);
  CHECK(copy[20].at(0) == 2);
  CHECK(a[3].size() == 1U);

  auto const moved = std::move(a);
  CHECK(moved[3].size() == 1U);
  CHECK(moved[20].at(0) == 2);
}

TEST_CASE("copy and move with allocator keep all elements") {
  using vec = cista::raw::vector<std::any>;

  auto a = vec{1, 2, 3};
  CHECK(vec(a, vec::allocator_type{}).size() == 3U);
  CHECK(vec(std::move(a), vec::allocator_type{}).size() == 3U);
}

TEST_CASE("growth beyond the largest power of two of size_type") {
  using vec = cista::basic_vector<int, cista::raw::ptr, false, std::uint8_t>;

  auto v = vec{};
  for (auto i = 0; i != 255; ++i) {
    v.push_back(i);
  }
  CHECK(v.size() == 255U);
  CHECK(v.front() == 0);
  CHECK(v.back() == 254);
}

// Tree node: a vector of nodes that own vectors of nodes.
struct tree_node {
  cista::raw::vector<tree_node> children_;
  int id_{0};
};

// The assignment destroys the old elements of the vector and with them the
// assigned one. Therefore, its content has to be taken before.
TEST_CASE("vector assignment from a vector owned by an element") {
  auto const make_tree = []() {
    auto root = cista::raw::vector<tree_node>{};
    root.emplace_back();
    root[0].id_ = 1;
    root[0].children_.resize(2U);
    root[0].children_[0].id_ = 2;
    root[0].children_[1].id_ = 3;
    root[0].children_[1].children_.resize(1U);
    root[0].children_[1].children_[0].id_ = 4;
    return root;
  };

  // Afterwards, the nodes 2 and 3 are at the top, 4 is still a child of 3.
  auto const check = [](cista::raw::vector<tree_node> const& v) {
    CHECK(v.size() == 2U);
    CHECK(v[0].id_ == 2);
    CHECK(v[1].id_ == 3);
    CHECK(v[1].children_.size() == 1U);
    CHECK(v[1].children_[0].id_ == 4);
  };

  auto copied = make_tree();
  auto const& children = copied[0].children_;
  copied = children;
  check(copied);

  auto moved = make_tree();
  moved = std::move(moved[0].children_);
  check(moved);
}

// The vector lives in the buffer, but the assigned string has its own memory on
// the heap. Assigning another vector has to free it (checked by the leak
// detection of the address sanitizer).
TEST_CASE("copy assignment to a deserialized vector") {
  using vec = cista::offset::vector<cista::offset::string>;
  auto const x = std::string(100U, 'x');
  auto const y = std::string(60U, 'y');

  auto original = vec{};
  original.emplace_back("a");
  original.emplace_back("b");
  auto buf = cista::serialize(original);

  auto* v = cista::deserialize<vec>(buf);
  (*v)[0] = x;
  CHECK((*v)[0] == x);

  auto other = vec{};
  other.emplace_back(y);
  other.emplace_back("c");
  other.emplace_back("d");
  *v = other;
  CHECK(v->size() == 3U);
  CHECK((*v)[0] == y);
  CHECK((*v)[2] == "d");
  CHECK(other.size() == 3U);

  // The new elements are on the heap, which the buffer does not free.
  v->~vec();
}

// std::any can hold a vector. So braces would create a vector with one entry
// (the original vector) instead of a copy.
TEST_CASE("vector copies elements that are vectors of any") {
  using any_vec = std::vector<std::any>;
  using vec = cista::raw::vector<any_vec>;
  auto const el = any_vec{1, 2, 3};
  auto const check = [](vec const& v, unsigned const size) {
    CHECK(v.size() == size);
    for (auto const& x : v) {
      CHECK(x.size() == 3U);
    }
  };

  auto v = vec{};
  v.emplace_back(el);
  check(v, 1U);
  v.insert(v.begin(), el);
  check(v, 2U);
  v.insert(v.begin(), 2U, el);
  check(v, 4U);
  v.resize(6U, el);
  check(v, 6U);

  // Copy construction, copy assignment and construction from a range.
  auto const copy = v;
  check(copy, 6U);
  auto assigned = vec{};
  assigned = v;
  check(assigned, 6U);
  check(vec(v.begin(), v.end()), 6U);
}
