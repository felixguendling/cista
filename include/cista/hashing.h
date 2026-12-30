#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <variant>

#include "cista/containers/cstring.h"
#include "cista/containers/offset_ptr.h"
#include "cista/containers/pair.h"
#include "cista/containers/string.h"
#include "cista/decay.h"
#include "cista/hash.h"
#include "cista/is_iterable.h"
#include "cista/reflection/for_each_field.h"
#include "cista/type_traits.h"

namespace cista {

namespace detail {

template <typename T, typename = void>
struct has_hash : std::false_type {};

template <typename T>
struct has_hash<T, std::void_t<decltype(std::declval<T>().hash())>>
    : std::true_type {};

template <typename T, typename = void>
struct has_seeded_hash : std::false_type {};

template <typename T>
struct has_seeded_hash<
    T, std::void_t<decltype(std::declval<T>().hash(std::declval<hash_t>()))>>
    : std::true_type {};

template <typename T, typename = void>
struct has_std_hash : std::false_type {};

template <typename T>
struct has_std_hash<
    T, std::void_t<decltype(std::declval<std::hash<T>>()(std::declval<T>()))>>
    : std::true_type {};

template <typename T, typename = void>
struct is_optional : std::false_type {};

template <typename T>
struct is_optional<std::optional<T>> : std::true_type {};

// Hashes a member or an element. C arrays do not decay to a pointer: a char
// array hashes like the string it holds (up to its size), every other array
// element by element, like cista::array.
template <typename T>
constexpr hash_t hash_element(T const& el, hash_t const seed);

}  // namespace detail

template <typename T>
inline constexpr bool has_hash_v = detail::has_hash<T>::value;

template <typename T>
inline constexpr bool has_seeded_hash_v = detail::has_seeded_hash<T>::value;

template <typename T>
inline constexpr bool has_std_hash_v = detail::has_std_hash<T>::value;

template <typename A, typename B>
struct is_hash_equivalent_helper : std::false_type {};

template <typename A, typename B>
constexpr bool is_hash_equivalent_v =
    is_hash_equivalent_helper<std::remove_cv_t<A>, std::remove_cv_t<B>>::value;

template <typename T>
constexpr bool is_string_like_v =
    is_string_v<std::remove_cv_t<T>> || is_char_array_v<T> ||
    std::is_same_v<T, char const*> ||
    std::is_same_v<std::remove_cv_t<T>, std::string> ||
    std::is_same_v<std::remove_cv_t<T>, std::string_view>;

template <typename A, typename B>
constexpr bool is_ptr_same = is_pointer_v<A> && is_pointer_v<B>;

template <typename T>
struct hashing;

template <typename T>
struct hashing {
  template <typename A, typename B>
  static constexpr bool is_hash_equivalent() noexcept {
    using DecayA = decay_t<A>;
    using DecayB = decay_t<B>;
    return is_hash_equivalent_v<DecayA, DecayB> ||
           std::is_same_v<DecayA, DecayB> ||
           (is_string_like_v<DecayA> && is_string_like_v<DecayB>) ||
           std::is_convertible_v<A, B> || is_ptr_same<DecayA, DecayB>;
  }

  template <typename T1>
  static constexpr hashing<T1> create() noexcept {
    static_assert(is_hash_equivalent<T, T1>(), "Incompatible types");
    return hashing<T1>{};
  }

  constexpr hash_t operator()(T const& el,
                              hash_t const seed = BASE_HASH) const {
    using Type = decay_t<T>;
    if constexpr (has_hash_v<Type>) {
      return hash_combine(el.hash(), seed);
    } else if constexpr (has_seeded_hash_v<Type>) {
      return el.hash(seed);
    } else if constexpr (is_pointer_v<Type>) {
      return hash_combine(seed, reinterpret_cast<intptr_t>(ptr_cast(el)));
    } else if constexpr (is_char_array_v<Type>) {
      // The string that the array holds, like a char array member, and like
      // the comparison with a string, which stops at the first '\0', too.
      return detail::hash_element(el, seed);
    } else if constexpr (is_string_like_v<Type>) {
      using std::begin;
      using std::end;
      return el.size() == 0U
                 ? hash_combine(seed, 4103837467515670910ULL)
                 : hash(std::string_view{&(*begin(el)), el.size()}, seed);
    } else if constexpr (std::is_signed_v<Type>) {
      return hash_combine(seed, static_cast<std::int64_t>(el));
    } else if constexpr (std::is_scalar_v<Type>) {
      return hash_combine(seed, el);
    } else if constexpr (detail::is_optional<Type>::value) {
      return el.has_value() ? hashing<typename Type::value_type>{}(*el, seed)
                            : hash_combine(seed, 5867927371045383952ULL);
    } else if constexpr (has_std_hash_v<Type>) {
      return hash_combine(std::hash<Type>()(el), seed);
    } else if constexpr (is_iterable_v<Type>) {
      auto h = hash_combine(seed, ITERABLE_HASH);
      for (auto const& v : el) {
        h = detail::hash_element(v, h);
      }
      return h;
    } else if constexpr (to_tuple_works_v<Type>) {
      auto h = seed;
      for_each_field(el, [&h](auto&& f) { h = detail::hash_element(f, h); });
      detail::for_each_bit_field_value(el, [&h](auto const v) {
        h = hashing<std::decay_t<decltype(v)>>{}(v, h);
      });
      return h;
    } else if constexpr (is_strong_v<Type>) {
      return hashing<typename Type::value_t>{}(el.v_, seed);
    } else {
      static_assert(has_hash_v<Type> || std::is_scalar_v<Type> ||
                        has_std_hash_v<Type> || is_iterable_v<Type> ||
                        to_tuple_works_v<Type> || is_strong_v<Type>,
                    "Implement hash");
    }
  }
};

namespace detail {

template <typename T>
constexpr hash_t hash_element(T const& el, hash_t const seed) {
  if constexpr (is_char_array_v<T>) {
    auto n = std::size_t{0U};
    while (n != std::extent_v<T> && el[n] != '\0') {
      ++n;
    }
    // Like a string, which has a hash of its own if it is empty.
    return n == 0U ? hash_combine(seed, 4103837467515670910ULL)
                   : hash(std::string_view{el, n}, seed);
  } else if constexpr (std::is_array_v<T>) {
    auto h = hash_combine(seed, ITERABLE_HASH);
    for (auto const& v : el) {
      h = hash_element(v, h);
    }
    return h;
  } else {
    return hashing<std::decay_t<T>>{}(el, seed);
  }
}

}  // namespace detail

template <typename Rep, typename Period>
struct hashing<std::chrono::duration<Rep, Period>> {
  hash_t operator()(std::chrono::duration<Rep, Period> const& el,
                    hash_t const seed = BASE_HASH) {
    return hashing<Rep>{}(el.count(), seed);
  }
};

template <typename Clock, typename Duration>
struct hashing<std::chrono::time_point<Clock, Duration>> {
  hash_t operator()(std::chrono::time_point<Clock, Duration> const& el,
                    hash_t const seed = BASE_HASH) {
    return hashing<Duration>{}(el.time_since_epoch(), seed);
  }
};

template <typename T1, typename T2>
struct hashing<std::pair<T1, T2>> {
  constexpr hash_t operator()(std::pair<T1, T2> const& el,
                              hash_t const seed = BASE_HASH) {
    hash_t h = seed;
    h = hashing<T1>{}(el.first, h);
    h = hashing<T2>{}(el.second, h);
    return h;
  }
};

template <typename T1, typename T2>
struct hashing<pair<T1, T2>> {
  constexpr hash_t operator()(pair<T1, T2> const& el,
                              hash_t const seed = BASE_HASH) {
    hash_t h = seed;
    h = hashing<T1>{}(el.first, h);
    h = hashing<T2>{}(el.second, h);
    return h;
  }
};

template <typename... Args>
struct hashing<std::tuple<Args...>> {
  constexpr hash_t operator()(std::tuple<Args...> const& el,
                              hash_t const seed = BASE_HASH) {
    hash_t h = seed;
    std::apply(
        [&h](auto&&... args) {
          ((h = hashing<std::decay_t<decltype(args)>>{}(args, h)), ...);
        },
        el);
    return h;
  }
};

template <typename... Args>
struct hashing<std::variant<Args...>> {
  constexpr hash_t operator()(std::variant<Args...> const& el,
                              hash_t const seed = BASE_HASH) {
    hash_t h = hash_combine(seed, el.index());
    std::visit(
        [&](auto&& arg) { h = hashing<std::decay_t<decltype(arg)>>{}(arg, h); },
        el);
    return h;
  }
};

template <>
struct hashing<char const*> {
  hash_t operator()(char const* el, hash_t const seed = BASE_HASH) {
    return hash(std::string_view{el}, seed);
  }
};

template <typename... Args>
hash_t build_hash(Args const&... args) {
  hash_t h = BASE_HASH;
  ((h = hashing<decltype(args)>{}(args, h)), ...);
  return h;
}

template <typename... Args>
hash_t build_seeded_hash(hash_t const seed = BASE_HASH, Args const&... args) {
  hash_t h = seed;
  ((h = hashing<decltype(args)>{}(args, h)), ...);
  return h;
}

}  // namespace cista
