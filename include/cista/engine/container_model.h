#pragma once

// What the serializer knows about Cista's own functions and class templates:
// one description per container (container_model). Every analysis derives its
// answer from that description, so there is a single place to extend for a new
// container.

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

template <typename T, mode Mode>
struct is_verbatim_integer_vector : std::false_type {};

template <typename T, template <typename> typename Ptr, bool Indexed,
          typename SizeType, mode Mode>
struct is_verbatim_integer_vector<basic_vector<T, Ptr, Indexed, SizeType>, Mode>
    : std::bool_constant<std::is_integral_v<T> && !std::is_same_v<T, bool> &&
                         (sizeof(T) == 1 ||
                          !endian_conversion_necessary<Mode>())> {};

// True if a T owns memory: loading claims it, so that no two owners share it.
template <typename T>
struct is_owner : std::false_type {};

template <typename T, template <typename> typename Ptr, bool Indexed,
          typename SizeType>
struct is_owner<basic_vector<T, Ptr, Indexed, SizeType>> : std::true_type {};

template <typename Ptr>
struct is_owner<generic_string<Ptr>> : std::true_type {};

template <typename Ptr>
struct is_owner<basic_string<Ptr>> : std::true_type {};

template <typename Ptr>
struct is_owner<basic_string_view<Ptr>> : std::true_type {};

template <typename Ptr>
struct is_owner<generic_cstring<Ptr>> : std::true_type {};

template <typename Ptr>
struct is_owner<basic_cstring<Ptr>> : std::true_type {};

template <typename T, typename Ptr>
struct is_owner<basic_unique_ptr<T, Ptr>> : std::true_type {};

template <typename T, template <typename> typename Ptr, typename GetKey,
          typename GetValue, typename Hash, typename Eq>
struct is_owner<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
    : std::true_type {};

// A type can have a function `bool cista_is_consistent() const`: loading calls
// it after everything in the object has been converted and checked.
template <typename T, typename = void>
struct has_consistency_check : std::false_type {};

template <typename T>
struct has_consistency_check<
    T, std::void_t<decltype(std::declval<T const&>().cista_is_consistent())>>
    : std::true_type {};

template <typename T>
inline constexpr bool has_consistency_check_v = has_consistency_check<T>::value;

#if CISTA_HAS_REFLECTION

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
// Pointer: how it points to the block that it owns, void if it has none.
template <storage_kind Storage, typename Children, typename Words = type_list<>,
          typename Pointer = void>
struct model_of {
  static constexpr auto known = true;
  static constexpr auto storage = Storage;
  using children = Children;
  using words = Words;
  using pointer = Pointer;
};

template <typename T, typename Pointer>
using block_model =
    model_of<storage_kind::block, type_list<T>, type_list<>, Pointer>;

template <typename Pointer>
using string_model =
    model_of<storage_kind::other, type_list<>, type_list<>, Pointer>;

// A type without a model is unknown, and unknown always means "do the work".
template <typename T>
struct container_model {
  static constexpr auto known = false;
  static constexpr auto storage = storage_kind::other;
  using children = type_list<>;
  using words = type_list<>;
  using pointer = void;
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
template <typename Vec, typename Key>
struct container_model<basic_bitvec<Vec, Key>>
    : model_of<storage_kind::object, type_list<Vec>,
               type_list<typename basic_bitvec<Vec, Key>::size_type>> {};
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
    : block_model<T, Ptr<T>> {};
template <typename T, typename Ptr>
struct container_model<basic_unique_ptr<T, Ptr>> : block_model<T, Ptr> {};
template <typename T, template <typename> typename Ptr, typename GetKey,
          typename GetValue, typename Hash, typename Eq>
struct container_model<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
    : block_model<T, Ptr<T>> {};

template <typename Ptr>
struct container_model<generic_string<Ptr>> : string_model<Ptr> {};
template <typename Ptr>
struct container_model<basic_string<Ptr>> : string_model<Ptr> {};
template <typename Ptr>
struct container_model<basic_string_view<Ptr>> : string_model<Ptr> {};
template <typename Ptr>
struct container_model<generic_cstring<Ptr>> : string_model<Ptr> {};
template <typename Ptr>
struct container_model<basic_cstring<Ptr>> : string_model<Ptr> {};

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
  using pointer = void;  // see the children
};

template <typename T>
inline constexpr bool has_container_model_v = container_model<T>::known;

template <typename T>
using container_children_t = typename container_model<T>::children;

template <typename T>
using container_words_t = typename container_model<T>::words;

template <typename T>
inline constexpr bool has_object_model_v =
    container_model<T>::known &&
    container_model<T>::storage == storage_kind::object;

// The container T owns a block that it points to ...
template <typename T>
inline constexpr bool points_to_block_v =
    !std::is_void_v<typename container_model<T>::pointer>;

// ... with a raw pointer.
template <typename T>
inline constexpr bool has_raw_block_pointer_v =
    std::is_pointer_v<typename container_model<T>::pointer>;

// True if T keeps its children in raw storage, with padding between them that
// the layout model cannot see (a tuple). optional and variant do so, too, but
// storage_kind::tagged says that already.
template <typename T>
inline constexpr bool has_hidden_padding_v = false;
template <typename... T>
inline constexpr bool has_hidden_padding_v<tuple<T...>> =
    (std::size_t{0U} + ... + sizeof(T)) != sizeof(tuple<T...>);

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

#if CISTA_BACKEND == CISTA_BACKEND_PACKS

// A binding pack names the members of a base class, too: for
// `struct points : vector<int> {};` the generic functions are the best match,
// and they would read the pointer and the size of the vector as plain members.
// The functions of the vector would never be called. Listed here: the
// containers whose functions do more than visit their members. (Only declared:
// for decltype. The reflection engine asks the compiler instead, and so finds
// the functions of the user, too.)
template <typename T, template <typename> typename Ptr, bool Indexed,
          typename SizeType>
void container_with_hooks(basic_vector<T, Ptr, Indexed, SizeType> const*);
template <typename Ptr>
void container_with_hooks(generic_string<Ptr> const*);
template <typename Ptr>
void container_with_hooks(generic_cstring<Ptr> const*);
template <typename T, typename Ptr>
void container_with_hooks(basic_unique_ptr<T, Ptr> const*);
template <typename T, template <typename> typename Ptr, typename GetKey,
          typename GetValue, typename Hash, typename Eq>
void container_with_hooks(
    hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq> const*);
template <typename T>
void container_with_hooks(optional<T> const*);
template <typename... T>
void container_with_hooks(variant<T...> const*);
template <typename... T>
void container_with_hooks(tuple<T...> const*);
template <typename T>
void container_with_hooks(offset_ptr<T> const*);

template <typename T, typename = void>
struct inherits_container_members : std::false_type {};
template <typename T>
struct inherits_container_members<
    T, std::void_t<decltype(container_with_hooks(std::declval<T const*>()))>>
    : std::true_type {};

#endif

}  // namespace cista::detail
