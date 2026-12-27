#pragma once

// mode::ZERO_PADDING for cista_members() types: which bytes are padding?
//
// cista_members() may leave members out on purpose (bitvec does so with its
// size). They are copied with the bytes of their object and must keep their
// value, so a gap between the listed members is not padding for sure. It is
// known
//   - for every type with reflection,
//   - for trivially copyable types if the compiler has __builtin_clear_padding,
//   - for types that name the members they leave out:
//       auto cista_unlisted_members() { return std::tie(size_); }
//     (a derived class does not inherit this: it can have members of its own).
// The gaps of all other types are copied as they are.

#include <cstddef>
#include <algorithm>
#include <iterator>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "cista/engine/byte_range.h"
#include "cista/reflection/backend.h"
#include "cista/unused_param.h"

#if CISTA_HAS_REFLECTION
#include "cista/reflection/type_model.h"
#endif

#if defined(__has_builtin)
#if __has_builtin(__builtin_clear_padding)
#define CISTA_HAS_CLEAR_PADDING 1
#endif
#endif
#if !defined(CISTA_HAS_CLEAR_PADDING)
#define CISTA_HAS_CLEAR_PADDING 0
#endif

namespace cista::detail {

template <typename Class, typename Function>
Class class_of(Function Class::*);

template <typename T, typename = void>
struct has_unlisted_members : std::false_type {};

// Only a function of T itself: an inherited one does not know the members that
// T adds, and they would be taken for padding.
template <typename T>
struct has_unlisted_members<
    T, std::void_t<decltype(class_of(&T::cista_unlisted_members))>>
    : std::is_same<decltype(class_of(&T::cista_unlisted_members)),
                   std::remove_cv_t<T>> {};

template <typename T>
inline constexpr bool has_unlisted_members_v = has_unlisted_members<T>::value;

template <typename T>
inline constexpr bool can_clear_padding_v =
    CISTA_HAS_CLEAR_PADDING && std::is_trivially_copyable_v<T>;

// True if padding_bytes<T>() exists.
template <typename T>
inline constexpr bool knows_padding_v =
    CISTA_HAS_REFLECTION || can_clear_padding_v<T>;

#if CISTA_HAS_CLEAR_PADDING
// Clang writes one store for every padding byte of every element of an array,
// all in a row. Optimizing a function of that length takes hours for a long
// array: the call has a function of its own, which is compiled as it is.
template <typename T>
#if defined(__clang__)
[[clang::optnone]]
#endif
void clear_padding(T* const object) {
  __builtin_clear_padding(object);
}

template <typename T>
std::vector<byte_range> find_padding() {
  auto memory = std::vector<unsigned char>(sizeof(T) + alignof(T), 0xFFU);
  auto* object = static_cast<void*>(memory.data());
  auto space = memory.size();
  std::align(alignof(T), sizeof(T), object, space);
  clear_padding(static_cast<T*>(object));

  auto const* const bytes = static_cast<unsigned char const*>(object);
  auto r = std::vector<byte_range>{};
  for (auto i = std::size_t{0U}; i != sizeof(T); ++i) {
    if (bytes[i] != 0U) {
      continue;
    }
    if (r.empty() || r.back().offset_ + r.back().size_ != i) {
      r.push_back(byte_range{i, 0U});
    }
    ++r.back().size_;
  }
  return r;
}
#endif

#if CISTA_HAS_REFLECTION
// Appends the padding of a T at `base`. Like padding_v<T>, but the elements of
// a long array are visited at run time: see lists_padding_v.
template <typename T>
void append_padding(std::vector<byte_range>& r, std::size_t const base) {
  using Type = std::remove_cv_t<T>;
  constexpr auto const add = [](std::vector<byte_range>& to,
                                std::size_t const at, auto const& ranges) {
    for (auto const& x : ranges) {
      to.push_back(byte_range{at + x.offset_, x.size_});
    }
  };
  if constexpr (!has_padding_v<Type>) {
    CISTA_UNUSED_PARAM(r)
    CISTA_UNUSED_PARAM(base)
    CISTA_UNUSED_PARAM(add)
  } else if constexpr (lists_padding_v<Type>) {
    add(r, base, padding_v<Type>);
  } else if constexpr (std::is_array_v<Type>) {
    using Element = std::remove_extent_t<Type>;
    for (auto i = std::size_t{0U}; i != std::extent_v<Type>; ++i) {
      append_padding<Element>(r, base + i * sizeof(Element));
    }
  } else if constexpr (has_overlap(^^Type)) {
    // The padding of a member can hold another member: only the complete list
    // knows.
    add(r, base, padding_v<Type>);
  } else {
    add(r, base, own_padding_v<Type>);
    template for (constexpr auto m : subobjects_v<Type>) {
      if constexpr (!std::meta::is_bit_field(m)) {
        append_padding<typename[:std::meta::type_of(m):]>(
            r, base + extent_of(m).offset_);
      }
    }
  }
}

// The same list as padding_v<T>: sorted, neighbours merged.
template <typename T>
std::vector<byte_range> find_padding_by_layout() {
  auto parts = std::vector<byte_range>{};
  append_padding<T>(parts, 0U);
  std::sort(begin(parts), end(parts),
            [](byte_range const& a, byte_range const& b) {
              return a.offset_ < b.offset_;
            });
  auto r = std::vector<byte_range>{};
  for (auto const& x : parts) {
    if (!r.empty() && r.back().offset_ + r.back().size_ == x.offset_) {
      r.back().size_ += x.size_;
    } else {
      r.push_back(x);
    }
  }
  return r;
}
#endif

// The bytes of T that carry no data, through nested objects. The compiler is
// asked first, so that builds with and without reflection agree.
template <typename T>
auto const& padding_bytes() {
  static_assert(knows_padding_v<T>);
#if CISTA_HAS_CLEAR_PADDING
  if constexpr (can_clear_padding_v<T>) {
    static auto const padding = find_padding<T>();
    return padding;
  } else
#endif
  {
#if CISTA_HAS_REFLECTION
    if constexpr (lists_padding_v<T>) {
      return padding_v<T>;
    } else {
      static auto const padding = find_padding_by_layout<T>();
      return padding;
    }
#endif
  }
}

// False if no two subobjects of T overlap, however deep: then no member lies in
// the tail padding of another one. Without reflection, nobody knows.
template <typename T>
constexpr bool may_share_bytes() {
#if CISTA_HAS_REFLECTION
  return has_overlap(^^T);
#else
  return true;
#endif
}

// The ranges are sorted and do not overlap. (A binary search: a long array of
// padded elements has a range per element, and is asked for every one of them.)
template <typename T>
bool is_padding_byte(std::size_t const offset) {
  auto const& ranges = padding_bytes<T>();
  auto const behind = std::upper_bound(
      std::begin(ranges), std::end(ranges), offset,
      [](std::size_t const x, byte_range const& r) { return x < r.offset_; });
  return behind != std::begin(ranges) && std::prev(behind)->contains(offset);
}

}  // namespace cista::detail
