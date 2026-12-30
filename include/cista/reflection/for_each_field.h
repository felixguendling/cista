#pragma once

#include <type_traits>
#include <utility>

#include "cista/force_inline.h"
#include "cista/reflection/to_tuple.h"

namespace cista {

template <typename T, typename Fn>
CISTA_FORCE_INLINE void for_each_ptr_field(T& t, Fn&& fn) {
  if constexpr (std::is_pointer_v<T>) {
    if (t != nullptr) {
      for_each_ptr_field(*t, std::forward<Fn>(fn));
    }
  } else if constexpr (std::is_scalar_v<T>) {
    fn(t);
  } else {
    [[maybe_unused]] auto const call = [&](auto* member)
                                           CISTA_LAMBDA_INLINE { fn(member); };
    apply_members(t, [&](auto&&... members)
                         CISTA_LAMBDA_INLINE { (call(&members), ...); });
  }
}

template <typename T, typename Fn>
void for_each_field(T& t, Fn&& fn) {
  if constexpr (std::is_pointer_v<T>) {
    if (t != nullptr) {
      for_each_field(*t, std::forward<Fn>(fn));
    }
  } else if constexpr (std::is_scalar_v<T>) {
    fn(t);
  } else {
    apply_members(t, [&](auto&&... members) { (fn(members), ...); });
  }
}

template <typename T, typename Fn>
void for_each_field(Fn&& fn) {
  T t{};
  for_each_field<T>(t, std::forward<Fn>(fn));
}

}  // namespace cista
