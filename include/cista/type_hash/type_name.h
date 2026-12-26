#pragma once

// Credits: Manu Sánchez (@Manu343726)
// https://github.com/Manu343726/ctti/blob/master/include/ctti/detail/pretty_function.hpp

#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>

namespace cista {

#if defined(_MSC_VER)
#define CISTA_SIG __FUNCSIG__
#elif defined(__clang__) || defined(__GNUC__)
#define CISTA_SIG __PRETTY_FUNCTION__
#else
#error unsupported compiler
#endif

namespace detail {

// What compilers write differently is left out of canonical type names. Every
// text is removed from what is left after removing the ones before it: without
// "struct", "construct" is "con" and contains no "const".
inline constexpr std::string_view left_out_of_type_names[] = {
    "{anonymous}::",  // GCC
    "(anonymous namespace)::",  // Clang
    "`anonymous-namespace'::",  // MSVC
    "struct",  // MSVC "struct my_struct" vs "my_struct"
    "const",  // MSVC "char const*" vs "const char*"
    " "};  // MSVC

// The only one of these texts that can start with c: no two of them start with
// the same character.
constexpr std::size_t left_out_text_starting_with(char const c) noexcept {
  switch (c) {
    case '{': return 0U;
    case '(': return 1U;
    case '`': return 2U;
    case 's': return 3U;
    case 'c': return 4U;
    case ' ': return 5U;
    default: return 6U;
  }
}

// The canonical form of a type name. (Only plain members and positions: during
// constant evaluation, every call costs compile time, and GCC hashes the whole
// text for every pointer to a character that is passed to a function.)
struct canonical_type_name {
  // The first position at or after pos that is left after removing the first n
  // texts.
  constexpr std::size_t skip_left_out(std::size_t pos,
                                      std::size_t const n) const noexcept {
    while (pos != size_) {
      auto const i = left_out_text_starting_with(name_[pos]);
      if (i >= n) {
        break;
      }
      auto const text = left_out_of_type_names[i];
      auto next = pos + 1U;
      for (auto k = std::size_t{1U}; k != text.size(); ++k, ++next) {
        next = skip_left_out(next, i);
        if (next == size_ || name_[next] != text[k]) {
          return pos;
        }
      }
      pos = next;
    }
    return pos;
  }

  // Calls fn(c) for every character of the canonical form from position pos to
  // the first one at or after `to`. Returns the position of that one.
  template <typename Fn>
  constexpr std::size_t for_each_char(std::size_t pos, std::size_t const to,
                                      Fn&& fn) const {
    constexpr auto const n = std::size(left_out_of_type_names);
    auto const end = to < size_ ? to : size_;
    for (; pos < end; ++pos) {
      if (left_out_text_starting_with(name_[pos]) != n) {
        pos = skip_left_out(pos, n);
        if (pos >= end) {
          break;
        }
      }
      fn(name_[pos]);
    }
    return pos;
  }

  char const* name_;
  std::size_t size_;
};

}  // namespace detail

inline void canonicalize_type_name(std::string& s) {
  auto size = std::size_t{0U};
  detail::canonical_type_name{s.data(), s.size()}.for_each_char(
      0U, s.size(), [&](char const c) { s[size++] = c; });
  s.resize(size);
}

template <typename T>
constexpr std::string_view type_str() {
#if defined(__clang__)
  constexpr std::string_view prefix =
      "std::string_view cista::type_str() [T = ";
  constexpr std::string_view suffix = "]";
#elif defined(_MSC_VER)
  constexpr std::string_view prefix =
      "class std::basic_string_view<char,struct std::char_traits<char> > "
      "__cdecl cista::type_str<";
  constexpr std::string_view suffix = ">(void)";
#else
  constexpr std::string_view prefix =
      "constexpr std::string_view cista::type_str() [with T = ";
  constexpr std::string_view suffix =
      "; std::string_view = std::basic_string_view<char>]";
#endif

  // (Without the size, constant evaluation would count the characters.)
  auto sig = std::string_view{CISTA_SIG, sizeof(CISTA_SIG) - 1U};
  sig.remove_prefix(prefix.size());
  sig.remove_suffix(suffix.size());
  return sig;
}

inline std::string canonical_type_str(std::string_view const type_name) {
  auto s = std::string{type_name};
  canonicalize_type_name(s);
  return s;
}

template <typename T>
std::string canonical_type_str() {
  return canonical_type_str(type_str<T>());
}

}  // namespace cista

#undef CISTA_SIG
