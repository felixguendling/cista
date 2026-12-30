#pragma once

#include <optional>
#include <type_traits>
#include <utility>

#include "cista/construct.h"
#include "cista/exception.h"

namespace cista {

template <typename T>
struct optional {
  optional() = default;

  template <typename... Ts,
            typename = std::enable_if_t<
                !(sizeof...(Ts) == 1U &&
                  (std::is_base_of_v<optional, std::decay_t<Ts>> && ...))>>
  optional(Ts&&... t) noexcept(std::is_nothrow_constructible_v<T, Ts...>) {
    construct_in_place<T>(&storage_[0], std::forward<Ts>(t)...);
    valid_ = true;
  }

  template <typename... Ts>
  optional(std::nullopt_t) noexcept {}

  optional(optional const& other) {
    if (other.has_value()) {
      new (&storage_[0]) T(other.value());
      valid_ = true;
    }
  }
  optional& operator=(optional const& other) { return copy(other); }

  optional(optional&& other) noexcept { move(std::forward<optional>(other)); }
  optional& operator=(optional&& other) noexcept {
    return move(std::forward<optional>(other));
  }

  ~optional() { reset(); }

  void reset() noexcept {
    if (valid_) {
      valid_ = false;
      reinterpret_cast<T*>(&storage_[0])->~T();
    }
  }

  optional& copy(optional const& other) {
    if (&other != this) {
      auto tmp = optional(other);
      move(std::move(tmp));
    }
    return *this;
  }

  optional& move(optional&& other) {
    if (&other == this) {
      return *this;
    }

    if (other.has_value()) {
      auto tmp = T(std::move(other.value()));
      reset();
      new (&storage_[0]) T(std::move(tmp));
      valid_ = true;
    } else {
      reset();
    }

    return *this;
  }

  T const& value() const {
    if (!valid_) {
      throw_exception(std::bad_optional_access{});
    }
    return *reinterpret_cast<T const*>(&storage_[0]);
  }

  T& value() {
    if (!valid_) {
      throw_exception(std::bad_optional_access{});
    }
    return *reinterpret_cast<T*>(&storage_[0]);
  }

  bool has_value() const noexcept { return valid_; }
  explicit operator bool() const noexcept { return valid_; }

  T* operator->() noexcept { return reinterpret_cast<T*>(&storage_[0]); }
  T const* operator->() const noexcept {
    return reinterpret_cast<T const*>(&storage_[0]);
  }

  T& operator*() noexcept { return *reinterpret_cast<T*>(&storage_[0]); }
  T const& operator*() const noexcept {
    return *reinterpret_cast<T const*>(&storage_[0]);
  }

  friend bool operator==(optional const& a, optional const& b) {
    return a.valid_ == b.valid_ && (!a.valid_ || *a == *b);
  }
  friend bool operator!=(optional const& a, optional const& b) {
    return !(a == b);
  }
  friend bool operator<(optional const& a, optional const& b) {
    return b.valid_ && (!a.valid_ || *a < *b);
  }
  friend bool operator<=(optional const& a, optional const& b) {
    return !a.valid_ || (b.valid_ && *a <= *b);
  }
  friend bool operator>(optional const& a, optional const& b) { return b < a; }
  friend bool operator>=(optional const& a, optional const& b) {
    return b <= a;
  }

  bool valid_{false};
  alignas(std::alignment_of_v<T>) unsigned char storage_[sizeof(T)];
};

}  // namespace cista
