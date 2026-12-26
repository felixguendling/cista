#pragma once

#include "cista/reflection/backend.h"
#include "cista/reflection/for_each_field.h"

#include <cstddef>
#include <limits>
#include <type_traits>

namespace cista {

template <typename T, typename MemberType>
std::size_t member_index(MemberType T::* const member_ptr) {
  auto i = 0U, field_index = std::numeric_limits<unsigned>::max();
  T t{};
  cista::for_each_field(t, [&](auto&& m) {
    if constexpr (std::is_same_v<decltype(&m), decltype(&(t.*member_ptr))>) {
      if (&m == &(t.*member_ptr)) {
        field_index = i;
      }
    }
    ++i;
  });
  return field_index;
}

#if CISTA_HAS_REFLECTION

namespace detail {

template <typename T>
struct member_pointer_class;

template <typename T, typename M>
struct member_pointer_class<M T::*> {
  using type = T;
};

}  // namespace detail

// member_index<&T::m>(): the index of member m, at compile time and without
// an instance of T (reflection builds only). Like member_index(&T::m), it
// counts the members in the order in which Cista reads them. Not for a type
// with cista_members(): only a call of that function tells its order.
template <auto MemberPtr>
consteval std::size_t member_index() {
  using T = typename detail::member_pointer_class<decltype(MemberPtr)>::type;
  static_assert(!detail::has_cista_members_v<T>,
                "cista::member_index<&T::m>(): T has cista_members(), which "
                "decides the order of the members at run time; use "
                "cista::member_index(&T::m)");
  auto i = std::size_t{0U};
  auto index = std::numeric_limits<std::size_t>::max();
  template for (constexpr auto m : detail::fields_v<T>) {
    if constexpr (!std::meta::is_base(m) &&
                  !std::meta::is_reference_type(std::meta::type_of(m))) {
      if constexpr (std::is_same_v<decltype(&[:m:]), decltype(MemberPtr)>) {
        if (&[:m:] == MemberPtr) {
          index = i;
        }
      }
    }
    ++i;
  }
  if (index == std::numeric_limits<std::size_t>::max()) {
    throw "cista::member_index: not a serialized member";
  }
  return index;
}

#endif

}  // namespace cista
