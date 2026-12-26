// Every container must be known to all parts of the library that need to know
// it: the container model, the type
// hash and the static type hash. The containers are found with reflection: a
// new one fails the first test until it is listed here, and the other tests
// until it is described everywhere.

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/serialization.h"
#endif

#if CISTA_HAS_REFLECTION

#include <chrono>
#include <cstdint>
#include <algorithm>
#include <array>
#include <meta>
#include <string>
#include <string_view>

namespace {

namespace data = cista::offset;
using key_t = cista::strong<std::uint32_t, struct key_tag>;
struct element {
  int x;
};

// A specialization of every alias in cista::offset, written with the alias.
constexpr auto aliases = std::array{^^data::ptr<int>,
                                    ^^data::vector<int>,
                                    ^^data::indexed_vector<int>,
                                    ^^data::vector_map<key_t, int>,
                                    ^^data::bitvec,
                                    ^^data::generic_cstring,
                                    ^^data::cstring,
                                    ^^data::fws_multimap<key_t, int>,
                                    ^^data::generic_string,
                                    ^^data::generic_u8string,
                                    ^^data::generic_u16string,
                                    ^^data::generic_u32string,
                                    ^^data::string,
                                    ^^data::u8string,
                                    ^^data::u16string,
                                    ^^data::u32string,
                                    ^^data::string_view,
                                    ^^data::u8string_view,
                                    ^^data::u16string_view,
                                    ^^data::u32string_view,
                                    ^^data::hash_map<int, int>,
                                    ^^data::hash_set<int>,
                                    ^^data::mutable_fws_multimap<key_t, int>,
                                    ^^data::nvec<key_t, int, 2U>,
                                    ^^data::unique_ptr<int>,
                                    ^^data::rtree<int>,
                                    ^^data::vecvec<key_t, int>,
                                    ^^data::sparse_vecvec<key_t, int>};

// Types without an alias there.
constexpr auto others = std::array{
    ^^cista::array<int, 2U>,
    ^^cista::bitset<65U>,
    ^^cista::indexed<element>,
    ^^cista::optional<int>,
    ^^cista::pair<int, short>,
    ^^cista::strong<int, struct tag>,
    ^^cista::tuple<int, short>,
    ^^cista::variant<int, short>,
    ^^std::pair<int, short>,
    ^^std::chrono::seconds,
    ^^std::chrono::time_point<std::chrono::system_clock, std::chrono::seconds>};

consteval std::string_view unlisted_containers() {
  using namespace std::meta;
  auto r = std::string{};
  for (auto const m : members_of(^^cista::offset, access_context::current())) {
    auto const listed = std::ranges::any_of(aliases, [&](info const a) {
      return a == m || (has_template_arguments(a) && template_of(a) == m);
    });
    if ((is_alias_template(m) || is_type_alias(m)) && !listed) {
      r += std::string{identifier_of(m)} + " ";
    }
  }
  return std::define_static_string(r);
}

template <typename Fn>
void for_each_container(Fn&& fn) {
  template for (constexpr auto t : aliases) {
    fn.template operator()<typename[:std::meta::dealias(t):]>();
  }
  template for (constexpr auto t : others) {
    fn.template operator()<typename[:std::meta::dealias(t):]>();
  }
}

using save_t = cista::serialization_context<cista::buf<>, cista::mode::NONE>;
using load_t = cista::deserialization_context<cista::mode::NONE>;

// Not a container, but Cista has overloads for it.
static_assert(
    cista::detail::is_known_serialize_v<save_t, cista::offset_ptr<int>>);
static_assert(
    cista::detail::is_known_deserialize_v<load_t, cista::offset_ptr<int>>);

// A type hash that reads the members of T describes any such type.
template <typename T>
constexpr bool is_hashed_by_structure =
    cista::is_pointer_v<T> || cista::to_tuple_works_v<T>;

}  // namespace

TEST_CASE("containers: every alias in cista::offset is listed") {
  constexpr auto const missing = unlisted_containers();
  CHECK(missing == "");
}

TEST_CASE("containers: the engine knows what each of them holds") {
  using namespace cista::detail;
  auto missing = std::string{};
  for_each_container([&]<typename T>() {
    constexpr auto const has_overload = is_container_serialize_v<save_t, T> ||
                                        (is_known_deserialize_v<load_t, T> &&
                                         !is_generic_deserialize_v<load_t, T>);
    if constexpr (cista::is_pointer_v<T>) {
      // needs no description
    } else if constexpr (!is_known_serialize_v<save_t, T> ||
                         !is_known_deserialize_v<load_t, T> ||
                         (has_overload && !has_container_model_v<T>) ||
                         !has_nested_types_v<T>) {
      missing += std::string{cista::qualified_name<T>()} + "\n";
    }
  });
  CHECK(missing == "");
}

TEST_CASE("containers: each of them has a type hash") {
  auto missing = std::string{};
  for_each_container([&]<typename T>() {
    if constexpr (!cista::detail::type_hash_rule<T>::value &&
                  !is_hashed_by_structure<T>) {
      missing += std::string{cista::qualified_name<T>()} + "\n";
    }
  });
  CHECK(missing == "");
}

TEST_CASE("containers: each of them has a static type hash") {
  auto missing = std::string{};
  for_each_container([&]<typename T>() {
    // Only the generic function registers T itself, and it works for types that
    // are hashed by their structure only.
    constexpr auto const done =
        cista::static_type_hash(cista::null<T>(), cista::hash_data<64U>{})
            .done_;
    if (done.find(cista::static_type2str_hash<T>()) != done.end() &&
        !is_hashed_by_structure<T>) {
      missing += std::string{cista::qualified_name<T>()} + "\n";
    }
  });
  CHECK(missing == "");
}

#endif  // CISTA_HAS_REFLECTION
