#pragma once

#include <cstddef>
#include <type_traits>
#include <utility>

#include "cista/containers/array.h"
#include "cista/reflection/for_each_field.h"

namespace cista::detail {

template <typename T>
struct as_cista_array {
  using type = T;
};

template <typename T, std::size_t Size>
struct as_cista_array<T[Size]> {
  using type = array<typename as_cista_array<T>::type, Size>;
};

// The type that a member of a struct is hashed as. A C array is hashed like
// cista::array if only the C++26 backends accept it. The C++17 backend accepts
// arrays with one element, and all arrays that cista_members() returns: they
// have hashes of their own that must not change.
template <typename Struct, typename Member>
struct hashed_member {
  using type = Member;
};

template <typename Struct, typename T, std::size_t Size>
struct hashed_member<Struct, T[Size]>
    : std::conditional<has_cista_members_v<Struct> ||
                           sizeof(T[Size]) ==
                               sizeof(std::remove_all_extents_t<T>),
                       T[Size], typename as_cista_array<T[Size]>::type> {};

// What is hashed of a bit-field: its width in bits and the size of the declared
// type.
template <std::size_t Bits, std::size_t Size>
struct bit_field_shape {};

// What is hashed of a skipped member: the place that it takes (in bits). Its
// value is not serialized, but the members after it are where it lets them be.
template <std::size_t Offset, std::size_t Size, std::size_t Alignment>
struct skipped_shape {};

#if CISTA_HAS_REFLECTION
template <typename T, std::size_t... I>
auto bit_field_shapes(std::index_sequence<I...>)
    -> type_list<bit_field_shape<std::meta::bit_size_of(bit_fields_v<T>[I]),
                                 sizeof(field_type_t<bit_fields_v<T>[I]>)>...>;

template <typename T>
using bit_field_shapes_t = decltype(bit_field_shapes<T>(
    std::make_index_sequence<bit_fields_v<T>.size()>{}));

consteval std::size_t member_alignment_of(std::meta::info const m) {
  return std::meta::alignment_of(
      std::meta::is_bit_field(m) ? std::meta::type_of(m) : m);
}

template <typename T, std::size_t... I>
auto skipped_shapes(std::index_sequence<I...>)
    -> type_list<skipped_shape<bit_offset_of(skipped_fields_v<T>[I]),
                               bits_of(skipped_fields_v<T>[I]),
                               member_alignment_of(skipped_fields_v<T>[I])>...>;

template <typename T>
using skipped_shapes_t = decltype(skipped_shapes<T>(
    std::make_index_sequence<skipped_fields_v<T>.size()>{}));
#else
template <typename T>
using bit_field_shapes_t = type_list<>;
template <typename T>
using skipped_shapes_t = type_list<>;
#endif

template <typename Struct, typename... Member, typename... BitField,
          typename... Skipped>
auto hashed_members(type_list<Member...>, type_list<BitField...>,
                    type_list<Skipped...>)
    -> type_list<typename hashed_member<Struct, Member>::type..., BitField...,
                 Skipped...>;

// Everything that is hashed of the struct T, in order.
template <typename T>
using hashed_members_t = decltype(hashed_members<T>(
    member_types_t<T>{}, bit_field_shapes_t<T>{}, skipped_shapes_t<T>{}));

}  // namespace cista::detail
