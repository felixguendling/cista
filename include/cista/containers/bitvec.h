#pragma once

#include <cassert>
#include <cinttypes>
#include <algorithm>
#include <atomic>
#include <iosfwd>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

#include "cista/atomic.h"
#include "cista/bit_counting.h"
#include "cista/containers/vector.h"
#include "cista/hash.h"
#include "cista/strong.h"

namespace cista {

template <typename Vec, typename Key = typename Vec::size_type>
struct basic_bitvec {
  using block_t = typename Vec::value_type;
  using size_type = typename Vec::size_type;
  static constexpr auto const bits_per_block =
      static_cast<size_type>(sizeof(block_t) * 8);

  constexpr basic_bitvec() noexcept {}
  basic_bitvec(std::string_view s) { set(s); }
  basic_bitvec(size_type const size) { resize(size); }
  constexpr basic_bitvec(Vec&& v)
      : size_{v.size() * bits_per_block},  // inaccurate for loading mmap vector
        blocks_{std::move(v)} {}
  constexpr basic_bitvec(Vec&& v, size_type const size)
      : size_{size},  // inaccurate for loading mmap vector
        blocks_{std::move(v)} {}
  static constexpr basic_bitvec max(size_type const size) {
    basic_bitvec ret;
    ret.resize(size);
    for (auto& b : ret.blocks_) {
      b = std::numeric_limits<block_t>::max();
    }
    return ret;
  }

  auto cista_members() noexcept { return std::tie(blocks_); }
  auto cista_unlisted_members() noexcept { return std::tie(size_); }

  static constexpr size_type num_blocks(size_type num_bits) {
    return static_cast<size_type>(num_bits / bits_per_block +
                                  (num_bits % bits_per_block == 0 ? 0 : 1));
  }

  void zero_out() {
    for (auto& b : blocks_) {
      b = 0U;
    }
  }

  void one_out() {
    for (auto& b : blocks_) {
      b = ~block_t{0};
    }
  }

  void resize(size_type const new_size) {
    if (new_size == size_) {
      return;
    }

    if (!empty() && (size_ % bits_per_block) != 0U) {
      blocks_[blocks_.size() - 1] &=
          ~((~block_t{0}) << (size_ % bits_per_block));
    }
    blocks_.resize(num_blocks(new_size));
    size_ = new_size;
  }

  void set(std::string_view s) {
    assert(std::all_of(begin(s), end(s),
                       [](char const c) { return c == '0' || c == '1'; }));
    resize(static_cast<size_type>(s.size()));
    for (auto i = size_type{0U}; i != size_; ++i) {
      set(Key{i}, s[s.size() - i - 1U] != '0');
    }
  }

  constexpr void set(Key const i, bool const val = true) noexcept {
    assert(i < size_);
    assert((to_idx(i) / bits_per_block) < blocks_.size());
    auto& block = blocks_[static_cast<size_type>(to_idx(i)) / bits_per_block];
    auto const bit = to_idx(i) % bits_per_block;
    auto const mask = block_t{1U} << bit;
    block = (block & ~mask) | (static_cast<block_t>(val) << bit);
  }

  template <bool IsAtomic = false>
  void set(Key const i, bool const val = true) noexcept {
    if constexpr (!IsAtomic) {
      set(i, val);
    } else {
      assert(i < size_);
      assert((to_idx(i) / bits_per_block) < blocks_.size());

      auto const bit = to_idx(i) % bits_per_block;
      auto& block = blocks_[static_cast<size_type>(to_idx(i)) / bits_per_block];
      if (val) {
        fetch_or(block, block_t{1U} << bit);
      } else {
        fetch_and(block, (~block_t{0U} ^ (block_t{1U} << bit)));
      }
    }
  }

  void reset() noexcept {
    blocks_ = {};
    size_ = 0U;
  }

  bool operator[](Key const i) const noexcept { return test(i); }

  std::size_t count() const noexcept {
    if (empty()) {
      return 0;
    }
    auto sum = std::size_t{0U};
    for (auto i = size_type{0U}; i != blocks_.size() - 1; ++i) {
      sum += popcount(blocks_[i]);
    }
    return sum + popcount(sanitized_last_block());
  }

  constexpr bool test(Key const i) const noexcept {
    if (i >= size_) {
      return false;
    }
    assert((i / bits_per_block) < blocks_.size());
    auto const block =
        blocks_[static_cast<size_type>(to_idx(i)) / bits_per_block];
    auto const bit = (to_idx(i) % bits_per_block);
    return (block & (block_t{1U} << bit)) != 0U;
  }

  template <typename Fn>
  void for_each_set_bit(Fn&& f) const {
    if (empty()) {
      return;
    }
    auto const check_block = [&](size_type const i, block_t block) {
      while (block != 0U) {
        auto const bit = trailing_zeros(block);
        f(Key{i * bits_per_block + bit});
        block &= block - 1U;
      }
    };
    for (auto i = size_type{0U}; i != blocks_.size() - 1; ++i) {
      check_block(i, blocks_[i]);
    }
    check_block(blocks_.size() - 1, sanitized_last_block());
  }

  // iterate bits set in (*this & o)
  template <typename Fn>
  void for_each_set_bit(basic_bitvec const& o, Fn&& f) const {
    if (empty() || o.empty()) {
      return;
    }
    assert(blocks_.size() == o.blocks_.size());
    auto const check_block = [&](size_type const i, block_t block) {
      while (block != 0U) {
        auto const bit = trailing_zeros(block);
        f(Key{i * bits_per_block + bit});
        block &= block - 1U;
      }
    };
    for (auto i = size_type{0U}; i != blocks_.size() - 1; ++i) {
      check_block(i, blocks_[i] & o.blocks_[i]);
    }
    check_block(blocks_.size() - 1,
                sanitized_last_block() & o.sanitized_last_block());
  }

  // iterate bits set in (*this & ~o)
  template <typename Fn>
  void for_each_set_bit_and_not(basic_bitvec const& o, Fn&& f) const {
    if (empty()) {
      return;
    }
    if (o.empty()) {
      for_each_set_bit(std::forward<Fn>(f));
      return;
    }
    assert(blocks_.size() == o.blocks_.size());
    auto const check_block = [&](size_type const i, block_t block) {
      while (block != 0U) {
        auto const bit = trailing_zeros(block);
        f(Key{i * bits_per_block + bit});
        block &= block - 1U;
      }
    };
    for (auto i = size_type{0U}; i != blocks_.size() - 1; ++i) {
      check_block(i, blocks_[i] & ~o.blocks_[i]);
    }
    check_block(blocks_.size() - 1,
                sanitized_last_block() & ~o.sanitized_last_block());
  }

  std::optional<Key> next_set_bit(Key const k) const {
    auto const i = static_cast<size_type>(to_idx(k));
    if (i >= size()) {
      return std::nullopt;
    }

    auto const last_block_idx = blocks_.size() - 1U;
    auto block_idx = i / bits_per_block;
    auto block = block_idx == last_block_idx ? sanitized_last_block()
                                             : blocks_[block_idx];
    block &= (~block_t{0U}) << (i % bits_per_block);

    while (true) {
      if (block != 0U) {
        return Key{block_idx * bits_per_block + trailing_zeros(block)};
      }
      if (block_idx == last_block_idx) {
        return std::nullopt;
      }
      ++block_idx;
      block = block_idx == last_block_idx ? sanitized_last_block()
                                          : blocks_[block_idx];
    }
  }

  std::optional<Key> get_next(std::atomic_size_t& next) const {
    while (true) {
      auto expected = next.load();
      auto const idx = next_set_bit(Key{static_cast<base_t<Key>>(expected)});
      if (!idx.has_value()) {
        return std::nullopt;
      }
      if (next.compare_exchange_weak(
              expected, static_cast<std::size_t>(to_idx(*idx)) + 1U)) {
        return *idx;
      }
    }
  }

  size_type size() const noexcept { return size_; }
  bool empty() const noexcept { return size() == 0U; }

  bool any() const noexcept {
    if (empty()) {
      return false;
    }
    for (auto i = size_type{0U}; i != blocks_.size() - 1; ++i) {
      if (blocks_[i] != 0U) {
        return true;
      }
    }
    return sanitized_last_block() != 0U;
  }

  bool none() const noexcept { return !any(); }

  block_t sanitized_last_block() const noexcept {
    if ((size_ % bits_per_block) != 0) {
      return blocks_[blocks_.size() - 1] &
             ~((~block_t{0}) << (size_ % bits_per_block));
    } else {
      return blocks_[blocks_.size() - 1];
    }
  }

  hash_t hash(hash_t const seed) const noexcept {
    auto h = hash_combine(seed, ITERABLE_HASH);
    if (empty()) {
      return h;
    }
    for (auto i = size_type{0U}; i != blocks_.size() - 1; ++i) {
      h = hash_combine(h, blocks_[i]);
    }
    return hash_combine(h, sanitized_last_block());
  }

  std::string str() const {
    auto s = std::string(size_, '0');
    for_each_set_bit([&](Key const i) {
      s[size_ - static_cast<size_type>(to_idx(i)) - 1U] = '1';
    });
    return s;
  }

  friend bool operator==(basic_bitvec const& a,
                         basic_bitvec const& b) noexcept {
    if (a.size() != b.size()) {
      return false;
    }

    if (a.empty() && b.empty()) {
      return true;
    }

    for (auto i = size_type{0U}; i != a.blocks_.size() - 1; ++i) {
      if (a.blocks_[i] != b.blocks_[i]) {
        return false;
      }
    }
    return a.sanitized_last_block() == b.sanitized_last_block();
  }

  friend bool operator<(basic_bitvec const& a, basic_bitvec const& b) noexcept {
    assert(a.size() == b.size());
    if (a.empty() && b.empty()) {
      return false;
    }

    auto const a_last = a.sanitized_last_block();
    auto const b_last = b.sanitized_last_block();
    if (a_last < b_last) {
      return true;
    } else if (b_last < a_last) {
      return false;
    }

    for (auto i = a.blocks_.size() - 1U; i != 0U; --i) {
      auto const idx = i - 1U;
      if (a.blocks_[idx] < b.blocks_[idx]) {
        return true;
      } else if (b.blocks_[idx] < a.blocks_[idx]) {
        return false;
      }
    }

    return false;
  }
  friend bool operator!=(basic_bitvec const& a,
                         basic_bitvec const& b) noexcept {
    return !(a == b);
  }

  friend bool operator>(basic_bitvec const& a, basic_bitvec const& b) noexcept {
    return !(a.empty() && b.empty()) && b < a;
  }

  friend bool operator<=(basic_bitvec const& a,
                         basic_bitvec const& b) noexcept {
    return (a.empty() && b.empty()) || !(a > b);
  }

  friend bool operator>=(basic_bitvec const& a,
                         basic_bitvec const& b) noexcept {
    return (a.empty() && b.empty()) || !(a < b);
  }

  basic_bitvec& operator&=(basic_bitvec const& o) noexcept {
    assert(size() == o.size());

    for (auto i = size_type{0U}; i < blocks_.size(); ++i) {
      blocks_[i] &= o.blocks_[i];
    }
    return *this;
  }

  basic_bitvec& operator|=(basic_bitvec const& o) noexcept {
    assert(size() == o.size());

    for (auto i = size_type{0U}; i < blocks_.size(); ++i) {
      blocks_[i] |= o.blocks_[i];
    }
    return *this;
  }

  basic_bitvec& operator^=(basic_bitvec const& o) noexcept {
    assert(size() == o.size());

    for (auto i = size_type{0U}; i < blocks_.size(); ++i) {
      blocks_[i] ^= o.blocks_[i];
    }
    return *this;
  }

  basic_bitvec operator~() const noexcept {
    auto copy = *this;
    for (auto& b : copy.blocks_) {
      b = ~b;
    }
    return copy;
  }

  friend basic_bitvec operator&(basic_bitvec const& lhs,
                                basic_bitvec const& rhs) noexcept {
    auto copy = lhs;
    copy &= rhs;
    return copy;
  }

  friend basic_bitvec operator|(basic_bitvec const& lhs,
                                basic_bitvec const& rhs) noexcept {
    auto copy = lhs;
    copy |= rhs;
    return copy;
  }

  friend basic_bitvec operator^(basic_bitvec const& lhs,
                                basic_bitvec const& rhs) noexcept {
    auto copy = lhs;
    copy ^= rhs;
    return copy;
  }

  basic_bitvec& operator>>=(std::size_t const shift) noexcept {
    if (shift >= size_) {
      zero_out();
      return *this;
    }

    if ((size_ % bits_per_block) != 0) {
      blocks_[blocks_.size() - 1] = sanitized_last_block();
    }

    if (blocks_.size() == 1U) {
      blocks_[0] >>= shift;
      return *this;
    } else {
      if (shift == 0U) {
        return *this;
      }

      auto const shift_blocks = shift / bits_per_block;
      auto const shift_bits = shift % bits_per_block;
      auto const border = blocks_.size() - shift_blocks - 1U;

      if (shift_bits == 0U) {
        for (auto i = std::size_t{0U}; i <= border; ++i) {
          blocks_[i] = blocks_[i + shift_blocks];
        }
      } else {
        for (auto i = std::size_t{0U}; i < border; ++i) {
          blocks_[i] =
              (blocks_[i + shift_blocks] >> shift_bits) |
              (blocks_[i + shift_blocks + 1] << (bits_per_block - shift_bits));
        }
        blocks_[border] = (blocks_[blocks_.size() - 1] >> shift_bits);
      }

      for (auto i = border + 1; i != blocks_.size(); ++i) {
        blocks_[i] = 0U;
      }

      return *this;
    }
  }

  basic_bitvec& operator<<=(std::size_t const shift) noexcept {
    if (shift >= size_) {
      zero_out();
      return *this;
    }

    if (blocks_.size() == 1U) {
      blocks_[0] <<= shift;
      return *this;
    } else {
      if (shift == 0U) {
        return *this;
      }

      auto const shift_blocks = shift / bits_per_block;
      auto const shift_bits = shift % bits_per_block;

      if (shift_bits == 0U) {
        for (auto i = size_type{blocks_.size() - 1}; i >= shift_blocks; --i) {
          blocks_[i] = blocks_[i - shift_blocks];
        }
      } else {
        for (auto i = size_type{blocks_.size() - 1}; i != shift_blocks; --i) {
          blocks_[i] =
              (blocks_[i - shift_blocks] << shift_bits) |
              (blocks_[i - shift_blocks - 1] >> (bits_per_block - shift_bits));
        }
        blocks_[shift_blocks] = blocks_[0] << shift_bits;
      }

      for (auto i = std::size_t{0U}; i != shift_blocks; ++i) {
        blocks_[i] = 0U;
      }

      return *this;
    }
  }

  basic_bitvec operator>>(std::size_t const i) const noexcept {
    auto copy = *this;
    copy >>= i;
    return copy;
  }

  basic_bitvec operator<<(std::size_t const i) const noexcept {
    auto copy = *this;
    copy <<= i;
    return copy;
  }

  friend std::ostream& operator<<(std::ostream& out, basic_bitvec const& b) {
    return out << b.str();
  }

  bool cista_is_consistent() const {
    return blocks_.size() == num_blocks(size_);
  }

  size_type size_{0U};
  Vec blocks_;
};

namespace offset {
using bitvec = basic_bitvec<vector<std::uint64_t>>;
}

namespace raw {
using bitvec = basic_bitvec<vector<std::uint64_t>>;
}

}  // namespace cista
