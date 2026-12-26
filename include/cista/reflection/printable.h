#pragma once

#include <array>
#include <ostream>

#ifndef CISTA_PRINTABLE_NO_VEC
#include <vector>
#endif

#include "cista/decay.h"
#include "cista/reflection/backend.h"
#include "cista/reflection/for_each_field.h"

#ifndef CISTA_PRINTABLE_NO_VEC
template <typename T>
std::ostream& operator<<(std::ostream& out, std::vector<T> const& v) {
  out << "[\n  ";
  auto first = true;
  for (auto const& e : v) {
    if (!first) {
      out << ",\n  ";
    }
    using Type = cista::decay_t<T>;
    if constexpr (std::is_enum_v<Type>) {
      out << static_cast<std::underlying_type_t<Type>>(e);
    } else {
      out << e;
    }
    first = false;
  }
  return out << "\n]";
}
#endif

namespace cista::detail {

// Prints x with print_one, a C array element by element. (Directly, it would be
// printed as an address.) Text ends at the first zero, or with the array.
template <typename T, typename Fn>
void print_member(std::ostream& out, T const& x, Fn&& print_one) {
  if constexpr (!std::is_array_v<T>) {
    print_one(x);
  } else if constexpr (std::is_same_v<std::remove_extent_t<T>, char>) {
    for (auto const c : x) {
      if (c == '\0') {
        break;
      }
      out << c;
    }
  } else {
    out << '[';
    auto first = true;
    for (auto const& e : x) {
      if (!first) {
        out << ", ";
      }
      first = false;
      print_member(out, e, print_one);
    }
    out << ']';
  }
}

}  // namespace cista::detail

template <typename... T>
constexpr std::array<char const*, sizeof...(T)> to_str_array(T... args) {
  return {args...};
}

#define CISTA_PRINTABLE(class_name, ...)                                    \
  friend std::ostream& operator<<(std::ostream& out, class_name const& o) { \
    constexpr auto const names = to_str_array(__VA_ARGS__);                 \
    bool first = true;                                                      \
    out << '{';                                                             \
    std::size_t i = 0U;                                                     \
    ::cista::for_each_field(o, [&](auto&& f) {                              \
      if (!first) {                                                         \
        out << ", ";                                                        \
      } else {                                                              \
        first = false;                                                      \
      }                                                                     \
      if (i < names.size()) {                                               \
        out << names[i] << '=';                                             \
      }                                                                     \
      ::cista::detail::print_member(out, f, [&](auto const& x) {            \
        using Type = ::cista::decay_t<decltype(x)>;                         \
        if constexpr (std::is_enum_v<Type>) {                               \
          out << static_cast<std::underlying_type_t<Type>>(x);              \
        } else {                                                            \
          out << x;                                                         \
        }                                                                   \
      });                                                                   \
      ++i;                                                                  \
    });                                                                     \
    return out << '}';                                                      \
  }

#if CISTA_HAS_REFLECTION

namespace cista {

// Prints {name=value, ...} with the member names taken from reflection.
// Enums are printed as their underlying value, as with
// CISTA_PRINTABLE.
template <typename T>
std::ostream& print(std::ostream& out, T const& o) {
  bool first = true;
  out << '{';
  ::cista::for_each_field_named(o, [&](std::string_view name, auto&& f) {
    if (!first) {
      out << ", ";
    } else {
      first = false;
    }
    if (!name.empty()) {
      out << name << '=';
    }
    detail::print_member(out, f, [&](auto const& x) {
      using Type = ::cista::decay_t<decltype(x)>;
      if constexpr (std::is_enum_v<Type>) {
        out << static_cast<std::underlying_type_t<Type>>(x);
      } else {
        out << x;
      }
    });
  });
  return out << '}';
}

}  // namespace cista

// Like CISTA_PRINTABLE, with the names of the members from reflection.
// Reflection builds only. CISTA_PRINTABLE(cls) keeps printing no names, so
// that its output does not depend on the build.
#define CISTA_PRINTABLE_NAMED(class_name)                                   \
  friend std::ostream& operator<<(std::ostream& out, class_name const& o) { \
    return ::cista::print(out, o);                                          \
  }

#endif
