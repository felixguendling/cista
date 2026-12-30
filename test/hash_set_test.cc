#define DOCTEST_CONFIG_NO_EXCEPTIONS
#include "doctest.h"

#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/hash_map.h"
#include "cista/containers/hash_set.h"
#include "cista/hash.h"
#include "cista/serialization.h"
#endif

TEST_CASE("hash_set test delete even") {
  auto const max = 250;
  cista::raw::hash_set<int> uut;
  for (auto j = 0; j < 10; ++j) {
    for (auto i = 0; i < max; ++i) {
      auto const res = uut.emplace(i);
      CHECK(res.second);
      CHECK(*res.first == i);
      CHECK(uut.find(i) != uut.end());
    }
    CHECK(uut.size() == max);
    for (auto i = 0; i < max; ++i) {
      auto const res = uut.emplace(i);
      CHECK(!res.second);
      CHECK(*res.first == i);
      if (i % 2 == 0) {
        uut.erase(i);
      }
    }
    CHECK(uut.size() == max / 2);
    for (auto it = begin(uut); it != end(uut); ++it) {
      CHECK(*it % 2 != 0);
      CHECK(*uut.find(*it) == *it);
      uut.erase(it);
    }
    CHECK(uut.empty());
  }
}

TEST_CASE("hash_set test delete half") {
  auto const max = 250;
  cista::raw::hash_set<int> uut;
  for (auto j = 0; j < 10; ++j) {
    for (auto i = 0; i < max; ++i) {
      auto const res = uut.emplace(i);
      CHECK(res.second);
      CHECK(*res.first == i);
      CHECK(uut.find(i) != uut.end());
    }
    CHECK(uut.size() == max);
    for (auto i = 0; i < max; ++i) {
      auto const res = uut.emplace(i);
      CHECK(!res.second);
      CHECK(*res.first == i);
      if (i >= max / 2) {
        uut.erase(i);
      }
    }
    CHECK(uut.size() == max / 2);
    for (auto it = begin(uut); it != end(uut); ++it) {
      CHECK(*it < max / 2);
      CHECK(*uut.find(*it) == *it);
      uut.erase(it);
    }
    CHECK(uut.empty());
  }
}

TEST_CASE("hash_map test") {
  auto const max = 250;
  cista::raw::hash_map<int, int> uut;
  for (auto i = 0; i < max; ++i) {
    auto const res = uut.emplace(i, i + 1);
    CHECK(res.second);
    CHECK(res.first->first == i);
    CHECK(res.first->second == i + 1);
    CHECK(uut.find(i) != uut.end());
  }
  for (auto i = 0; i < max; ++i) {
    auto const res = uut.emplace(i, i + 1);
    CHECK(!res.second);
    CHECK(res.first->first == i);
    CHECK(res.first->second == i + 1);
    if (i % 2 == 0) {
      uut.erase(i);
    }
  }
  for (auto it = begin(uut); it != end(uut); ++it) {
    CHECK(it->first % 2 != 0);
    CHECK(uut.find(it->first)->first == it->first);
    CHECK(uut.find(it->first)->second == it->second);
    uut.erase(it);
  }
  CHECK(uut.empty());
}

TEST_CASE("iterate empty hash_set test") {
  using namespace cista::raw;
  hash_set<vector<string>> v;
  for (auto& e : v) {
    (void)e;
    CHECK(false);
  }
}

#ifndef CISTA_TEST_NO_RAW_SERIALIZATION
TEST_CASE("serialize hash_set test") {
  using namespace cista;
  using namespace cista::raw;

  auto const make_e1 = []() {
    vector<string> e1;
    e1.emplace_back("short");
    e1.emplace_back("long long long long long long long");
    return e1;
  };

  auto const make_e2 = []() {
    vector<string> e2;
    e2.emplace_back("hello");
    e2.emplace_back("world");
    e2.emplace_back("yeah!");
    return e2;
  };

  auto const make_e3 = []() {
    vector<string> e3;
    e3.emplace_back("This");
    e3.emplace_back("is");
    e3.emplace_back("Sparta");
    e3.emplace_back("!!!");
    return e3;
  };

  using serialize_me_t = hash_set<vector<string>>;

  byte_buf buf;

  {
    serialize_me_t s;
    s.emplace(make_e1());
    s.emplace(make_e2());
    s.emplace(make_e3());
    buf = serialize(s);
  }  // EOL s

  auto const deserialized = deserialize<serialize_me_t>(buf);

  CHECK(deserialized->size() == 3U);

  CHECK(deserialized->find(make_e1()) != deserialized->end());
  CHECK(deserialized->find(make_e2()) != deserialized->end());
  CHECK(deserialized->find(make_e3()) != deserialized->end());

  CHECK(*deserialized->find(make_e1()) == make_e1());
  CHECK(*deserialized->find(make_e2()) == make_e2());
  CHECK(*deserialized->find(make_e3()) == make_e3());
}
#endif

TEST_CASE("hash_set self-assignment") {
  using namespace cista::raw;

  hash_set<string> s{"hash", "set", "self", "assignment"};
  s = s;

  CHECK(s.size() == 4);
  CHECK(s.find("hash") != s.end());
  CHECK(s.find("set") != s.end());
  CHECK(s.find("self") != s.end());
  CHECK(s.find("assignment") != s.end());
}

TEST_CASE("hash_map self-assignment") {
  using namespace cista::raw;

  hash_map<string, int> s{
      {"hash", 1}, {"map", 2}, {"self", 3}, {"assignment", 128}};
  s = s;

  CHECK(s.size() == 4);
  CHECK(s.find("hash") != s.end());
  CHECK(s.find("map") != s.end());
  CHECK(s.find("self") != s.end());
  CHECK(s.find("assignment") != s.end());

  CHECK(s["hash"] == 1);
  CHECK(s["map"] == 2);
  CHECK(s["self"] == 3);
  CHECK(s["assignment"] == 128);
}

TEST_CASE("hash_map move assignment destroys the previous entries") {
  auto const previous = std::make_shared<int>(1);
  auto a = cista::raw::hash_map<int, std::shared_ptr<int>>{};
  a.emplace(1, previous);
  CHECK(previous.use_count() == 2);

  auto b = cista::raw::hash_map<int, std::shared_ptr<int>>{};
  b.emplace(2, std::make_shared<int>(2));

  a = std::move(b);
  CHECK(previous.use_count() == 1);
  CHECK(a.size() == 1U);
  CHECK(*a.at(2) == 2);
  CHECK(b.empty());

  a = cista::raw::hash_map<int, std::shared_ptr<int>>{};
  CHECK(a.empty());
}

namespace {
struct nested {
  using map = cista::raw::hash_map<int, nested>;
  std::unique_ptr<map> children_;
};
}  // namespace

TEST_CASE("hash_map move assignment from a map owned by an entry") {
  auto inner = nested::map{};
  inner.emplace(2, nested{});
  auto root = nested::map{};
  root.emplace(1, nested{std::make_unique<nested::map>(std::move(inner))});

  root = std::move(*root.at(1).children_);
  CHECK(root.size() == 1U);
  CHECK(root.find(2) != root.end());
}

// Entry of a map that owns further maps and can be copied.
struct shared_nested {
  using map = cista::raw::hash_map<int, shared_nested>;
  std::shared_ptr<map> children_;
};

// The assignment destroys the old entries of root and with them the map that is
// being copied, so it must be copied before.
TEST_CASE("hash_map copy assignment from a map owned by an entry") {
  auto inner = shared_nested::map{};
  inner.emplace(2, shared_nested{});
  inner.emplace(3, shared_nested{});
  auto root = shared_nested::map{};
  root.emplace(1, shared_nested{std::make_shared<shared_nested::map>(inner)});

  root = std::as_const(*root.at(1).children_);
  CHECK(root.size() == 2U);
  CHECK(root.find(1) == root.end());
  CHECK(root.find(2) != root.end());
  CHECK(root.find(3) != root.end());

  // An empty map can be assigned as well.
  root = shared_nested::map{};
  CHECK(root.empty());
  auto const empty = shared_nested::map{};
  inner = empty;
  CHECK(inner.empty());
  inner.emplace(4, shared_nested{});
  CHECK(inner.size() == 1U);
}

// Key type that can be constructed from everything (like std::any), also from
// the hash_set itself.
struct any_key {
  struct hash {
    std::size_t operator()(any_key const& k) const {
      return static_cast<std::size_t>(k.value_);
    }
  };

  struct equal {
    bool operator()(any_key const& a, any_key const& b) const {
      return a.value_ == b.value_;
    }
  };

  any_key(int const value) : value_{value} {}

  template <typename T, typename = std::enable_if_t<
                            !std::is_same_v<std::decay_t<T>, any_key>>>
  any_key(T const&) : value_{-1} {}

  int value_;
};

TEST_CASE("hash_set move assignment with a key constructible from the set") {
  // The set {1, 2, 3} is moved. With hash_storage{std::move(other)}, the
  // initializer_list constructor would be selected: the result would be a set
  // with one entry (-1, constructed from the set) and b would keep its entries.
  using set = cista::raw::hash_set<any_key, any_key::hash, any_key::equal>;
  auto a = set{};
  auto b = set{};
  b.emplace(1);
  b.emplace(2);
  b.emplace(3);

  a = std::move(b);

  // All entries were moved to a, no entry was constructed from the set.
  CHECK(a.size() == 3U);
  CHECK(a.find(any_key{1}) != a.end());
  CHECK(a.find(any_key{2}) != a.end());
  CHECK(a.find(any_key{3}) != a.end());
  CHECK(a.find(any_key{-1}) == a.end());

  // The source is empty afterwards.
  CHECK(b.empty());
}

#ifndef _MSC_VER  // MSVC compiler bug :/
TEST_CASE("string view get") {
  using namespace cista::raw;

  hash_map<std::string, int> s;

  s[{"0"}] = 0;  // Calls std::string constructor with key_t const& overload
  s[string{"1"}] = 1;  // cista::string to std::string_view to std::string
  s["2"] = 2;  // Calls std::string constructor on insertion

  // operator[]
  CHECK(s[{"0"}] == 0);
  CHECK(s[string{"0"}] == 0);
  CHECK(s["0"] == 0);

  CHECK(s[{"1"}] == 1);
  CHECK(s[string{"1"}] == 1);
  CHECK(s["1"] == 1);

  CHECK(s[{"2"}] == 2);
  CHECK(s[string{"2"}] == 2);
  CHECK(s["2"] == 2);

  // .at()
  CHECK(s.at({"0"}) == 0);
  CHECK(s.at(string{"0"}) == 0);
  CHECK(s.at("0") == 0);

  CHECK(s.at({"1"}) == 1);
  CHECK(s.at(string{"1"}) == 1);
  CHECK(s.at("1") == 1);

  CHECK(s.at({"2"}) == 2);
  CHECK(s.at(string{"2"}) == 2);
  CHECK(s.at("2") == 2);

  // .find()
  CHECK(s.find({"0"})->second == 0);
  CHECK(s.find(string{"0"})->second == 0);
  CHECK(s.find("0")->second == 0);

  CHECK(s.find({"1"})->second == 1);
  CHECK(s.find(string{"1"})->second == 1);
  CHECK(s.find("1")->second == 1);

  CHECK(s.find({"2"})->second == 2);
  CHECK(s.find(string{"2"})->second == 2);
  CHECK(s.find("2")->second == 2);

  // .erase()
  CHECK(s.erase({"0"}) == 1);
  CHECK(s.erase(string{"0"}) == 0);
  CHECK(s.erase("0") == 0);

  CHECK(s.erase({"1"}) == 1);
  CHECK(s.erase(string{"1"}) == 0);
  CHECK(s.erase("1") == 0);

  CHECK(s.erase({"2"}) == 1);
  CHECK(s.erase(string{"2"}) == 0);
  CHECK(s.erase("2") == 0);
}
#endif

TEST_CASE("hash_set serialize after erase") {
  using set = cista::offset::hash_set<int>;
  for (auto n = 0; n != 70; ++n) {
    for (auto const step : {1, 2, 3}) {
      auto s = set{};
      for (auto i = 0; i != n; ++i) {
        s.emplace(i);
      }
      for (auto i = 0; i < n; i += step) {
        s.erase(i);
      }
      for (auto i = 0; i != 5; ++i) {
        auto const buf = cista::serialize(s);
        CHECK(*cista::deserialize<set>(buf) == s);
        s.emplace(1000 + i);
      }
    }
  }
}

// The key refers to a value stored in the map itself: "0" -> "1", "1" -> "2",
// ... Every map[key] adds the next entry. When the map grows, all entries are
// moved. So the key has to be copied before.
template <typename String>
void check_operator_with_own_value_as_key() {
  auto const str = [](int const i) {
    // Long enough to be stored on the heap.
    return String{std::to_string(i) + std::string(40U, 'x')};
  };

  auto m = cista::raw::hash_map<String, String>{};
  m[str(0)] = str(1);
  for (auto i = 0; i != 100; ++i) {
    auto const& next = m.at(str(i));
    m[next] = str(i + 2);
  }

  CHECK(m.size() == 101U);
  for (auto i = 0; i != 101; ++i) {
    CHECK(m.at(str(i)) == str(i + 1));
  }
}

TEST_CASE("hash_map operator[] with a value of the map as key") {
  check_operator_with_own_value_as_key<std::string>();
  check_operator_with_own_value_as_key<cista::raw::string>();
}

// There is nothing to rehash: no memory may be allocated, because an empty
// table doesn't free it (checked by the leak detection of the address
// sanitizer).
TEST_CASE("hash_set rehash") {
  auto s = cista::raw::hash_set<int>{};
  s.rehash();
  CHECK(s.empty());
  CHECK(s.capacity() == 0U);

  // With entries, all of them are still there.
  for (auto i = 0; i != 20; ++i) {
    s.emplace(i);
  }
  s.rehash();
  CHECK(s.size() == 20U);
  for (auto i = 0; i != 20; ++i) {
    CHECK(s.find(i) != s.end());
  }
}

// Set of integers that can be constructed from a list of anything (like a
// vector of std::any). With braces, a copy would be a list with one entry (-1,
// constructed from the original) instead of the original entries.
struct any_list {
  any_list(std::initializer_list<any_key> const l) {
    for (auto const& x : l) {
      entries_.push_back(x.value_);
    }
  }

  std::size_t hash() const { return entries_.size(); }
  friend bool operator==(any_list const& a, any_list const& b) {
    return a.entries_ == b.entries_;
  }

  std::vector<int> entries_;
};

struct any_list_hash {
  std::size_t operator()(any_list const& l) const { return l.hash(); }
};

TEST_CASE("hash_set copies and moves keys with an initializer_list ctor") {
  using set = cista::raw::hash_set<any_list, any_list_hash, std::equal_to<>>;
  auto const list = any_list{1, 2, 3};

  // Copy into the set, then move while the set grows.
  auto s = set{};
  s.insert(list);
  s.emplace(any_list{4, 5});
  s.emplace(any_list{6});
  s.emplace(any_list{7, 8, 9, 10});

  CHECK(s.size() == 4U);
  CHECK(s.at(list).entries_ == std::vector<int>{1, 2, 3});
}
