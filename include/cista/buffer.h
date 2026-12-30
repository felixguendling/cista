#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <algorithm>

#include "cista/verify.h"

namespace cista {

struct buffer final {
  constexpr buffer() noexcept : buf_(nullptr), size_(0U), capacity_(0U) {}

  explicit buffer(std::size_t const size)
      : buf_(std::malloc(size)), size_(size), capacity_(size) {
    verify(buf_ != nullptr, "buffer initialization failed");
  }

  explicit buffer(char const* str) : buffer(std::strlen(str)) {
    std::memcpy(buf_, str, size_);
  }

  buffer(char const* str, std::size_t size) : buffer(size) {
    std::memcpy(buf_, str, size_);
  }

  ~buffer() { free(); }

  buffer(buffer const&) = delete;
  buffer& operator=(buffer const&) = delete;

  buffer(buffer&& o) noexcept
      : buf_(o.buf_), size_(o.size_), capacity_(o.capacity_) {
    if (&o != this) {
      o.reset();
    }
  }

  buffer& operator=(buffer&& o) noexcept {
    if (&o == this) {
      return *this;
    }
    if (buf_ != nullptr) {
      free();
    }
    buf_ = o.buf_;
    size_ = o.size_;
    capacity_ = o.capacity_;
    o.reset();
    return *this;
  }

  std::size_t size() const noexcept { return size_; }

  std::uint8_t* data() noexcept { return static_cast<std::uint8_t*>(buf_); }
  std::uint8_t const* data() const noexcept {
    return static_cast<std::uint8_t const*>(buf_);
  }

  std::uint8_t* begin() noexcept { return data(); }
  std::uint8_t* end() noexcept { return data() + size_; }

  std::uint8_t const* begin() const noexcept { return data(); }
  std::uint8_t const* end() const noexcept { return data() + size_; }

  std::uint8_t& operator[](std::size_t const i) noexcept { return data()[i]; }
  std::uint8_t const& operator[](std::size_t const i) const noexcept {
    return data()[i];
  }

  void resize(std::size_t const size) {
    if (size > capacity_) {
      reserve(std::max(size, 2U * capacity_));
    }
    size_ = size;
  }

  void reserve(std::size_t const capacity) {
    if (capacity > capacity_) {
      auto* const buf = std::realloc(buf_, capacity);
      verify(buf != nullptr, "buffer allocation failed");
      buf_ = buf;
      capacity_ = capacity;
    }
  }

  void reset() noexcept {
    buf_ = nullptr;
    size_ = 0U;
    capacity_ = 0U;
  }

  void free() noexcept {
    if (buf_ != nullptr) {
      std::free(buf_);
      reset();
    }
  }

  void* buf_;
  std::size_t size_;
  std::size_t capacity_;
};

}  // namespace cista
