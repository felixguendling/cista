#pragma once

#include <cstddef>
#include <type_traits>
#include <utility>

#include "cista/decay.h"

// Credits: Implementation by Anatoliy V. Tomilov (@tomilov),
//          based on gist by Rafal T. Janik (@ChemiaAion)
//
// Resources:
// https://playfulprogramming.blogspot.com/2016/12/serializing-structs-with-c17-structured.html
// https://codereview.stackexchange.com/questions/142804/get-n-th-data-member-of-a-struct
// https://stackoverflow.com/questions/39768517/structured-bindings-width
// https://stackoverflow.com/questions/35463646/arity-of-aggregate-in-logarithmic-time
// https://stackoverflow.com/questions/38393302/returning-variadic-aggregates-struct-and-syntax-for-c17-variadic-template-c

namespace cista {

namespace detail {

struct instance {
  template <typename Type>
  operator Type() const;
};

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

// True if T{instance, instance, ...} compiles with one instance per index.
template <typename T, typename IndexSequence, typename = void>
struct takes_initializers : std::false_type {};

template <typename T, std::size_t... Indices>
struct takes_initializers<
    T, std::index_sequence<Indices...>,
    std::void_t<decltype(T{(static_cast<void>(Indices),
                            std::declval<instance>())...})>> : std::true_type {
};

#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

template <typename T, std::size_t N>
using takes_n_initializers = takes_initializers<T, std::make_index_sequence<N>>;

// Tries N, N + 1, N + 2, ...
template <typename T, std::size_t N = 1U>
constexpr std::size_t count_initializers_one_by_one() {
  if constexpr (takes_n_initializers<T, N>::value) {
    return count_initializers_one_by_one<T, N + 1U>();
  } else {
    return N - 1U;
  }
}

// Low initializers work (or Low is zero), High initializers do not.
template <typename T, std::size_t Low, std::size_t High>
constexpr std::size_t bisect_initializers() {
  if constexpr (High - Low == 1U) {
    return Low;
  } else {
    constexpr auto const middle = Low + (High - Low) / 2U;
    if constexpr (takes_n_initializers<T, middle>::value) {
      return bisect_initializers<T, middle, High>();
    } else {
      return bisect_initializers<T, Low, middle>();
    }
  }
}

// Tries 1, 2, 4, 8, ... and bisects the last step.
template <typename T, std::size_t N = 1U>
constexpr std::size_t count_initializers_in_steps() {
  if constexpr (takes_n_initializers<T, N>::value) {
    return count_initializers_in_steps<T, 2U * N>();
  } else {
    return bisect_initializers<T, N / 2U, N>();
  }
}

}  // namespace detail

// The largest n for which 1, 2, ..., n initializers all work.
//
// An aggregate that takes one initializer has default values for everything
// after its first member. From there on, a count can only fail because of a
// member that `instance` does not convert to, or because there are too many
// initializers, and then all larger counts fail, too: there are no gaps, and
// the search can take larger steps. The constructors of other classes can
// leave gaps.
template <typename T>
constexpr std::size_t arity() noexcept {
  using Type = decay_t<T>;
  if constexpr (std::is_aggregate_v<Type>) {
    return detail::count_initializers_in_steps<Type>();
  } else {
    return detail::count_initializers_one_by_one<Type>();
  }
}

}  // namespace cista
