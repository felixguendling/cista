#pragma once

// What the serializer knows about Cista's own functions and class templates:
// the return types that tell overloads apart, and one description per
// container (container_model). Every analysis derives its answer from that
// description, so there is a single place to extend for a new container.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

#include "cista/containers.h"
#include "cista/endian/conversion.h"
#include "cista/mode.h"
#include "cista/reflection/backend.h"
#include "cista/reflection/for_each_field.h"
#include "cista/strong.h"

namespace cista::detail {

// The generic serialize, deserialize, convert_endian_and_ptr, check_state and
// recurse return this tag instead of void. The engine asks the compiler which
// overload a call would pick: only types that the generic code handles are
// analysed, and every user or container overload is respected.
struct generic_tag {};

// Cista's own overloads return cista_overload, so that the engine can tell
// them from user overloads for the same type: a user may overload serialize
// for array<my_type, 2>, for example. The analyses use what they know about a
// Cista container only if Cista's own functions handle it.
#if CISTA_HAS_REFLECTION
struct cista_overload {};
#else
using cista_overload = void;
#endif

template <typename T, mode Mode>
struct is_verbatim_integer_vector : std::false_type {};

template <typename T, template <typename> typename Ptr, bool Indexed,
          typename SizeType, mode Mode>
struct is_verbatim_integer_vector<basic_vector<T, Ptr, Indexed, SizeType>, Mode>
    : std::bool_constant<std::is_integral_v<T> && !std::is_same_v<T, bool> &&
                         (sizeof(T) == 1 ||
                          !endian_conversion_necessary<Mode>())> {};

#if CISTA_HAS_REFLECTION

template <typename R>
inline constexpr bool is_generic_result_v = std::is_same_v<R, generic_tag>;

template <typename R>
inline constexpr bool is_cista_result_v =
    is_generic_result_v<R> || std::is_same_v<R, cista_overload>;

// True if the words of a T need no byte swap in this context. For numbers
// that Cista always converts (floats inside of structs are never converted).
template <typename Ctx, typename T>
inline constexpr bool word_verbatim_v =
    sizeof(T) == 1U || !endian_conversion_necessary<Ctx::MODE>();

// Where a container keeps its children.
enum class storage_kind : std::uint8_t {
  object,  // in the object, all of them alive
  tagged,  // in the object, whose tag says which one is alive: loading has to
           // check the tag, and the storage may be unused
  block,  // in a block that the object points to
  other  // anything else: nothing is skipped
};

// Children: the types that are serialized through the container.
// Words: the types of numbers that the container converts itself.
template <storage_kind Storage, typename Children, typename Words = type_list<>>
struct model_of {
  static constexpr auto known = true;
  static constexpr auto storage = Storage;
  using children = Children;
  using words = Words;
};

// A type without a model is unknown, and unknown always means "do the work".
template <typename T>
struct container_model {
  static constexpr auto known = false;
  static constexpr auto storage = storage_kind::other;
  using children = type_list<>;
  using words = type_list<>;
};

template <typename T, std::size_t N>
struct container_model<array<T, N>>
    : model_of<storage_kind::object, type_list<T>> {};
template <typename A, typename B>
struct container_model<pair<A, B>>
    : model_of<storage_kind::object, type_list<A, B>> {};
template <typename A, typename B>
struct container_model<std::pair<A, B>>
    : model_of<storage_kind::object, type_list<A, B>> {};
template <typename... T>
struct container_model<tuple<T...>>
    : model_of<storage_kind::object, type_list<T...>> {};
template <typename T, typename Tag>
struct container_model<strong<T, Tag>>
    : model_of<storage_kind::object, type_list<T>> {};
template <std::size_t Size>
struct container_model<bitset<Size>>
    : model_of<storage_kind::object,
               type_list<decltype(bitset<Size>::blocks_)>> {};
template <typename Rep, typename Period>
struct container_model<std::chrono::duration<Rep, Period>>
    : model_of<storage_kind::object, type_list<>, type_list<Rep>> {};
template <typename Clock, typename Dur>
struct container_model<std::chrono::time_point<Clock, Dur>>
    : model_of<storage_kind::object, type_list<>,
               type_list<typename Dur::rep>> {};

template <typename T>
struct container_model<optional<T>>
    : model_of<storage_kind::tagged, type_list<T>> {};
template <typename... T>
struct container_model<variant<T...>>
    : model_of<storage_kind::tagged, type_list<T...>,
               type_list<typename variant<T...>::index_t>> {};

template <typename T, template <typename> typename Ptr, bool Indexed,
          typename SizeType>
struct container_model<basic_vector<T, Ptr, Indexed, SizeType>>
    : model_of<storage_kind::block, type_list<T>> {};
template <typename T, typename Ptr>
struct container_model<basic_unique_ptr<T, Ptr>>
    : model_of<storage_kind::block, type_list<T>> {};
template <typename T, template <typename> typename Ptr, typename GetKey,
          typename GetValue, typename Hash, typename Eq>
struct container_model<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
    : model_of<storage_kind::block, type_list<T>> {};

template <typename Ptr>
struct container_model<generic_string<Ptr>>
    : model_of<storage_kind::other, type_list<>> {};
template <typename Ptr>
struct container_model<basic_string<Ptr>>
    : model_of<storage_kind::other, type_list<>> {};
template <typename Ptr>
struct container_model<basic_string_view<Ptr>>
    : model_of<storage_kind::other, type_list<>> {};
template <typename Ptr>
struct container_model<generic_cstring<Ptr>>
    : model_of<storage_kind::other, type_list<>> {};
template <typename Ptr>
struct container_model<basic_cstring<Ptr>>
    : model_of<storage_kind::other, type_list<>> {};

template <typename T, typename SizeType, template <typename> typename Vec,
          std::size_t Log2MaxEntriesPerBucket>
struct container_model<
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>> {
private:
  using map_t =
      dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>;

public:
  static constexpr auto known = true;
  static constexpr auto storage = storage_kind::other;
  using children = type_list<decltype(map_t::index_), decltype(map_t::data_),
                             decltype(map_t::free_buckets_),
                             decltype(map_t::element_count_)>;
  using words = type_list<>;
};

template <typename T>
inline constexpr bool has_container_model_v = container_model<T>::known;

template <typename T>
using container_children_t = typename container_model<T>::children;

template <typename Ctx, typename... Ts>
consteval bool all_words_verbatim(type_list<Ts...>) {
  return (word_verbatim_v<Ctx, Ts> && ...);
}

template <typename T>
inline constexpr bool is_reflected_aggregate_v =
    !std::is_scalar_v<T> && !std::is_array_v<T> && !std::is_union_v<T> &&
    to_tuple_works_v<T> && reflect_members_v<T>;

template <typename T>
inline constexpr bool is_cista_members_type_v =
    !std::is_scalar_v<T> && has_cista_members_v<T>;

#else

template <typename T>
inline constexpr bool is_reflected_aggregate_v = false;

#endif

}  // namespace cista::detail
