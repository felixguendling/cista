#pragma once

// The return types that tell the overloads of serialize, deserialize,
// convert_endian_and_ptr, check_state and recurse apart.

#include <type_traits>

#include "cista/reflection/backend.h"

namespace cista::detail {

// The reflection engine asks the compiler which function a call would pick
// (overload_query.h): only types that Cista's own functions handle are
// analysed, and every overload of the user is respected. Only specializations
// of Cista's functions are not seen.
//
// cista_overload<T>: what Cista's own overload for the container T returns. If
// a call returns it, the engine looks closer.
//
// generic_tag<T>: what the generic functions return for a T. As it is not void,
// a specialization that returns void does not compile, instead of being left
// out: it has to become an overload. (One that returns generic_tag<T> compiles,
// and is left out.) In the same way, `return cista::serialize(...);` in a
// function that returns void is a compile error.
//
// Without reflection nobody asks, and both are void: code that declares or
// specializes a generic function with `void` keeps working. A forward
// declaration that returns cista::detail::generic_tag<T> works in every build.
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
