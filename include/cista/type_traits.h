#pragma once

#include <type_traits>

namespace cista {

template <typename T, typename = void>
struct is_char_array_helper : std::false_type {};

template <std::size_t N>
struct is_char_array_helper<char const[N]> : std::true_type {};

template <std::size_t N>
struct is_char_array_helper<char[N]> : std::true_type {};

template <typename T>
constexpr bool is_char_array_v = is_char_array_helper<T>::value;

template <typename Ptr>
struct is_string_helper : std::false_type {};

template <class T>
constexpr bool is_string_v = is_string_helper<std::remove_cv_t<T>>::value;

template <typename T>
constexpr bool is_owning_rvalue_v =
    !std::is_lvalue_reference_v<T> &&
    !std::is_trivially_destructible_v<std::remove_reference_t<T>>;

template <typename T, typename... Args>
constexpr bool is_copy_or_move_v =
    sizeof...(Args) == 1U &&
    (std::is_same_v<std::remove_cv_t<T>,
                    std::remove_cv_t<std::remove_reference_t<Args>>> &&
     ...);

}  // namespace cista
