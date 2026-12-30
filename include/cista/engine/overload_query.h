#pragma once

// Which function does a call of serialize, deserialize, convert_endian_and_ptr,
// check_state or recurse pick for a type: the generic one, Cista's own overload
// for a container, or a function of the user?

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

#include "cista/containers.h"
#include "cista/engine/overload_tags.h"
#include "cista/offset_t.h"
#include "cista/reflection/backend.h"
#include "cista/strong.h"

#if CISTA_HAS_REFLECTION

namespace cista::detail {

// The return type alone does not tell: a function of the user that ends with
// `return cista::serialize(c, el, pos);` and returns decltype(auto) returns
// what Cista's function returns. So the question is asked with more candidates:
// twins of Cista's functions that differ from them only in being constrained.
//   - A twin is preferred to the function that it is a twin of. If the call
//     picks the twin, it would pick that function without it.
//   - Every overload that is preferred to Cista's function is preferred to the
//     twin, too. (If it is preferred because of its constraints, the call is
//     ambiguous: also not the twin.)
//
// The twins are only declared, and only the queries in their namespace find
// them. Their template parameters and signatures have to be the ones of the
// functions in serialization.h, in the same order.
struct twin {};

// No function accepts the call, or it is ambiguous.
struct none {};

struct any_fn {
  template <typename U>
  void operator()(U*) const;
};

// What each call returns. The calls are found through their arguments (Ctx is a
// type of cista), so it does not matter which overloads have been declared
// before. The twins are found because they are in the same namespace.
#define CISTA_QUERY(name, ...)                                          \
  struct name {                                                         \
    template <typename Ctx, typename El>                                \
    static auto call(int) -> std::type_identity<decltype(__VA_ARGS__)>; \
    template <typename Ctx, typename El>                                \
    static auto call(long) -> std::type_identity<none>;                 \
  }

#define CISTA_QUERIES                                                         \
  CISTA_QUERY(ask_serialize, serialize(std::declval<Ctx&>(),                  \
                                       std::declval<El>(), offset_t{}));      \
  CISTA_QUERY(ask_convert, convert_endian_and_ptr(std::declval<Ctx const&>(), \
                                                  std::declval<El>()));       \
  CISTA_QUERY(ask_check_state,                                                \
              check_state(std::declval<Ctx const&>(), std::declval<El>()));   \
  CISTA_QUERY(ask_deserialize,                                                \
              deserialize(std::declval<Ctx const&>(), std::declval<El>()));   \
  CISTA_QUERY(ask_recurse,                                                    \
              recurse(std::declval<Ctx const&>(), std::declval<El>(),         \
                      std::declval<any_fn>()))

// The first question: is it the generic function?
namespace generic_query {

template <typename Ctx, typename T>
  requires true
twin serialize(Ctx&, T const*, offset_t);

template <typename Ctx, typename T>
  requires true
twin convert_endian_and_ptr(Ctx const&, T*);

template <typename Ctx, typename T>
  requires true
twin check_state(Ctx const&, T*);

template <typename Ctx, typename T>
  requires true
twin deserialize(Ctx const&, T*);

template <typename Ctx, typename T, typename Fn>
  requires true
twin recurse(Ctx&, T*, Fn&&);

CISTA_QUERIES;

}  // namespace generic_query

// The second question, if the call returns what Cista's overload for the
// container T returns: is it that overload? It is only asked if there is one,
// so every container has twins of all functions, also of those that Cista does
// not overload for it.
//
// A new container needs a line here. Without it, its functions count as
// functions of the user: nothing is skipped, and container_model_test.cc fails.
namespace container_query {

#define CISTA_UNPACK(...) __VA_ARGS__

#define CISTA_TWINS(params, container)                              \
  template <typename Ctx, CISTA_UNPACK params>                      \
    requires true                                                   \
  twin serialize(Ctx&, CISTA_UNPACK container const*, offset_t);    \
  template <typename Ctx, CISTA_UNPACK params>                      \
    requires true                                                   \
  twin convert_endian_and_ptr(Ctx const&, CISTA_UNPACK container*); \
  template <typename Ctx, CISTA_UNPACK params>                      \
    requires true                                                   \
  twin check_state(Ctx const&, CISTA_UNPACK container*)

#define CISTA_TWINS_FN_LAST(params, container)              \
  CISTA_TWINS(params, container);                           \
  template <typename Ctx, CISTA_UNPACK params, typename Fn> \
    requires true                                           \
  twin recurse(Ctx&, CISTA_UNPACK container*, Fn&&)

#define CISTA_TWINS_FN_FIRST(params, container)             \
  CISTA_TWINS(params, container);                           \
  template <typename Ctx, typename Fn, CISTA_UNPACK params> \
    requires true                                           \
  twin recurse(Ctx&, CISTA_UNPACK container*, Fn&&)

CISTA_TWINS_FN_LAST((typename T), (offset_ptr<T>));
CISTA_TWINS_FN_LAST((typename T, template <typename> typename Ptr, bool Indexed,
                     typename TemplateSizeType),
                    (basic_vector<T, Ptr, Indexed, TemplateSizeType>));
CISTA_TWINS_FN_LAST((typename Ptr), (generic_string<Ptr>));
CISTA_TWINS_FN_LAST((typename Ptr), (generic_cstring<Ptr>));
CISTA_TWINS_FN_LAST((typename Ptr), (basic_string<Ptr>));
CISTA_TWINS_FN_LAST((typename Ptr), (basic_string_view<Ptr>));
CISTA_TWINS_FN_LAST((typename Ptr), (basic_cstring<Ptr>));
CISTA_TWINS_FN_LAST((typename T, typename Ptr), (basic_unique_ptr<T, Ptr>));
CISTA_TWINS_FN_LAST(
    (typename T, typename SizeType, template <typename> typename Vec,
     std::size_t Log2MaxEntriesPerBucket),
    (dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>));
CISTA_TWINS_FN_LAST((typename T, template <typename> typename Ptr,
                     typename GetKey, typename GetValue, typename Hash,
                     typename Eq),
                    (hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>));
CISTA_TWINS_FN_LAST((std::size_t Size), (bitset<Size>));
CISTA_TWINS_FN_LAST((typename Vec, typename Key), (basic_bitvec<Vec, Key>));
CISTA_TWINS_FN_LAST((typename T, std::size_t Size), (array<T, Size>));
CISTA_TWINS_FN_LAST((typename A, typename B), (pair<A, B>));
CISTA_TWINS_FN_LAST((typename A, typename B), (std::pair<A, B>));
CISTA_TWINS_FN_LAST((typename T, typename Tag), (strong<T, Tag>));
CISTA_TWINS_FN_LAST((typename Rep, typename Period),
                    (std::chrono::duration<Rep, Period>));
CISTA_TWINS_FN_LAST((typename Clock, typename Dur),
                    (std::chrono::time_point<Clock, Dur>));
CISTA_TWINS_FN_FIRST((typename... T), (variant<T...>));
CISTA_TWINS_FN_FIRST((typename... T), (tuple<T...>));
CISTA_TWINS_FN_FIRST((typename T), (optional<T>));

// Cista has no overload of deserialize for a container. (Declared, so that the
// queries are the same.)
void deserialize();

CISTA_QUERIES;

#undef CISTA_TWINS_FN_FIRST
#undef CISTA_TWINS_FN_LAST
#undef CISTA_TWINS
#undef CISTA_UNPACK

}  // namespace container_query

#undef CISTA_QUERIES
#undef CISTA_QUERY

enum class picked : std::uint8_t {
  generic,  // Cista's generic function
  container,  // Cista's overload for the container T
  user  // anything else
};

template <typename Query, typename Ctx, typename El>
using query_result_t =
    typename decltype(Query::template call<Ctx, El>(0))::type;

// El: the type of the argument, T* or T const*.
template <typename GenericQuery, typename ContainerQuery, typename Ctx,
          typename T, typename El>
consteval picked picked_function() {
  using result = query_result_t<GenericQuery, Ctx, El>;
  if constexpr (std::is_same_v<result, twin>) {
    return picked::generic;
  } else if constexpr (std::is_same_v<result, cista_overload<T>>) {
    return std::is_same_v<query_result_t<ContainerQuery, Ctx, El>, twin>
               ? picked::container
               : picked::user;
  } else {
    return picked::user;
  }
}

template <typename Ctx, typename T, typename El>
inline constexpr picked picked_serialize_v =
    picked_function<generic_query::ask_serialize,
                    container_query::ask_serialize, Ctx, T, El>();

template <typename Ctx, typename T>
inline constexpr picked picked_convert_v =
    picked_function<generic_query::ask_convert, container_query::ask_convert,
                    Ctx, T, T*>();

template <typename Ctx, typename T>
inline constexpr picked picked_check_state_v =
    picked_function<generic_query::ask_check_state,
                    container_query::ask_check_state, Ctx, T, T*>();

template <typename Ctx, typename T>
inline constexpr picked picked_deserialize_v =
    picked_function<generic_query::ask_deserialize,
                    container_query::ask_deserialize, Ctx, T, T*>();

template <typename Ctx, typename T>
inline constexpr picked picked_recurse_v =
    picked_function<generic_query::ask_recurse, container_query::ask_recurse,
                    Ctx, T, T*>();

}  // namespace cista::detail

#endif

// The question that every build can ask, also without constraints: is there any
// function for a T that is preferred to the generic one, of Cista or of the
// user? The twins here are not constrained. If only the generic function fits,
// it and its twin fit equally well, so the call is ambiguous. If another
// overload is preferred to it, that one is preferred to both.
namespace cista::detail::overload_query {

struct ignore_fn {
  template <typename U>
  void operator()(U*) const {}
};

template <typename Ctx, typename T>
void serialize(Ctx&, T const*, offset_t);
// Also a twin of Cista's function for a strong<>, which leaves everything to
// the function for its value: only a function of the user counts.
template <typename Ctx, typename T, typename Tag>
void serialize(Ctx&, strong<T, Tag> const*, offset_t);
template <typename Ctx, typename T>
void convert_endian_and_ptr(Ctx const&, T*);
template <typename Ctx, typename T>
void check_state(Ctx const&, T*);
template <typename Ctx, typename T>
void deserialize(Ctx const&, T*);
template <typename Ctx, typename T, typename Fn>
void recurse(Ctx&, T*, Fn&&);

// With a T*: Cista saves some objects through one, so functions of the user may
// take it. A function that takes a T const* accepts it, too.
template <typename Ctx, typename T, typename = void>
struct has_serialize : std::false_type {};
template <typename Ctx, typename T>
struct has_serialize<
    Ctx, T,
    std::void_t<decltype(serialize(std::declval<Ctx&>(), std::declval<T*>(),
                                   offset_t{}))>> : std::true_type {};

template <typename Ctx, typename T, typename = void>
struct has_convert : std::false_type {};
template <typename Ctx, typename T>
struct has_convert<Ctx, T,
                   std::void_t<decltype(convert_endian_and_ptr(
                       std::declval<Ctx const&>(), std::declval<T*>()))>>
    : std::true_type {};

template <typename Ctx, typename T, typename = void>
struct has_check_state : std::false_type {};
template <typename Ctx, typename T>
struct has_check_state<Ctx, T,
                       std::void_t<decltype(check_state(
                           std::declval<Ctx const&>(), std::declval<T*>()))>>
    : std::true_type {};

template <typename Ctx, typename T, typename = void>
struct has_deserialize : std::false_type {};
template <typename Ctx, typename T>
struct has_deserialize<Ctx, T,
                       std::void_t<decltype(deserialize(
                           std::declval<Ctx const&>(), std::declval<T*>()))>>
    : std::true_type {};

template <typename Ctx, typename T, typename = void>
struct has_recurse : std::false_type {};
template <typename Ctx, typename T>
struct has_recurse<
    Ctx, T,
    std::void_t<decltype(recurse(std::declval<Ctx const&>(), std::declval<T*>(),
                                 std::declval<ignore_fn>()))>>
    : std::true_type {};

}  // namespace cista::detail::overload_query
