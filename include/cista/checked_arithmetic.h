#pragma once

#include <limits>
#include <stdexcept>

#include "cista/decay.h"
#include "cista/exception.h"

namespace cista {

namespace detail {
[[noreturn]] inline void throw_overflow() {
  throw_exception(std::overflow_error("addition overflow"));
}
}  // namespace detail

template <typename Arg, typename... Args>
Arg checked_addition(Arg a1, Args... aN) {
  using Type = decay_t<Arg>;

  auto add_if_ok = [&](Arg const x) {
    if (x == 0) {
      return;
    }
    if (((x < 0) && (a1 < std::numeric_limits<Type>::min() - x)) ||
        ((x > 0) && (a1 > std::numeric_limits<Type>::max() - x))) {
      detail::throw_overflow();
    }
    a1 = a1 + x;
  };
  (add_if_ok(aN), ...);
  return a1;
}

template <typename Arg, typename... Args>
Arg checked_multiplication(Arg a1, Args... aN) {
  using Type = decay_t<Arg>;
  auto multiply_if_ok = [&](auto x) {
    if (a1 != 0 && ((std::numeric_limits<Type>::max() / a1) < x)) {
      detail::throw_overflow();
    }
    a1 = static_cast<Type>(a1 * x);
  };
  (multiply_if_ok(aN), ...);
  return a1;
}

}  // namespace cista
