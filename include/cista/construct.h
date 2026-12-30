#pragma once

#include <new>
#include <utility>

#include "cista/type_traits.h"

namespace cista {

template <typename T, typename... Args>
T* construct_in_place(void* target, Args&&... args) {
  if constexpr (is_copy_or_move_v<T, Args...>) {
    return new (target) T(std::forward<Args>(args)...);
  } else {
    return new (target) T{std::forward<Args>(args)...};
  }
}

}  // namespace cista
