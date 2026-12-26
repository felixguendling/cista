#pragma once

// The return types that tell the overloads of serialize, deserialize,
// convert_endian_and_ptr, check_state and recurse apart.

#include <type_traits>

#include "cista/reflection/backend.h"

namespace cista::detail {

// The reflection engine asks the compiler which overload a call would pick:
// only types that the generic code handles are analysed, and every user or
// container overload is respected.
//
// generic_tag<T>: what the generic functions return for a T. cista_overload<T>:
// what Cista's own overload for the container T returns, so that the engine
// can tell it from a user overload for the same type: a user may overload
// serialize for array<my_type, 2>, for example. The analyses use what they know
// about a Cista container only if Cista's own functions handle it.
//
// The tags name the type, and they are const: a function of the user that
// returns what one of Cista's functions returns must not be taken for it.
//   - `auto serialize(Ctx& c, my_type const* el, offset_t pos) {
//        ...; return cista::serialize(c, &el->member_, pos); }`
//     returns the tag of the type of the member, not of my_type.
//   - If it returns what Cista's function for my_type itself returns, `auto`
//     drops the const. (Only decltype(auto) keeps it: such a function is taken
//     for the one that it calls.)
//
// Without reflection nobody asks, and both are void: code that declares or
// specializes a generic function with `void` keeps working. In a reflection
// build this is a compile error, and so is `return cista::serialize(...);` in a
// function that returns void. A forward declaration that returns
// cista::detail::generic_tag<T> works in every build; a specialization has to
// become an overload, because the engine does not see specializations.
#if CISTA_HAS_REFLECTION

template <typename T>
struct generic_result {};

template <typename T>
struct overload_result {};

template <typename T>
using generic_tag = generic_result<std::remove_cv_t<T>> const;

template <typename T>
using cista_overload = overload_result<std::remove_cv_t<T>> const;

#else

template <typename T>
using generic_tag = void;

template <typename T>
using cista_overload = void;

#endif

// What Cista's own overload for *el returns: `return overload_tag(el);`. The
// type comes from the argument, so it cannot name another type than the
// function that returns it.
template <typename T>
constexpr cista_overload<T> overload_tag(T const*) noexcept {
  return cista_overload<T>();
}

}  // namespace cista::detail
