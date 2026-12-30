#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "cista/bit_counting.h"
#include "cista/containers/bitvec.h"
#include "cista/containers/vector.h"
#include "cista/containers/vecvec.h"
#include "cista/strong.h"

namespace cista {

template <typename Key, typename Value, typename Data, typename BitVec,
          typename KeyFrames>
struct basic_sparse_vecvec {
  using key_type = Key;
  using size_type = typename BitVec::size_type;
  using data_idx_t = typename KeyFrames::value_type;
  using const_bucket =
      decltype(std::declval<Data const&>()[std::declval<data_idx_t>()]);
  static constexpr auto const kBlockSize = size_type{512U};
  static constexpr auto const kBitsPerBlock = size_type{64U};

  struct const_iterator {
    using value_type = const_bucket;
    using difference_type = std::ptrdiff_t;
    using pointer = void;
    using reference = const_bucket;
    using iterator_category = std::forward_iterator_tag;

    const_bucket operator*() const {
      return v_->data_[v_->has_bucket_.test(i_) ? next_ : data_idx_t{0U}];
    }

    const_iterator& operator++() {
      if (v_->has_bucket_.test(i_)) {
        ++next_;
      }
      ++i_;
      return *this;
    }

    const_iterator operator++(int) {
      auto tmp = *this;
      ++(*this);
      return tmp;
    }

    bool operator==(const_iterator const& o) const { return i_ == o.i_; }
    bool operator!=(const_iterator const& o) const { return i_ != o.i_; }

    basic_sparse_vecvec const* v_{nullptr};
    size_type i_{0U};
    data_idx_t next_{1U};
  };

  static basic_sparse_vecvec with_default(std::initializer_list<Value> s) {
    auto v = basic_sparse_vecvec{};
    v.data_.emplace_back(s);
    return v;
  }

  template <typename Seq>
  void emplace_back(Seq const& s) {
    assert(data_.size() != 0U);
    auto const d = data_[data_idx_t{0U}];
    auto const has_bucket =
        !std::equal(std::begin(s), std::end(s), std::begin(d), std::end(d));
    add_key(has_bucket);
    if (has_bucket) {
      data_.emplace_back(s);
    }
  }

  void emplace_back(std::initializer_list<Value> s) {
    emplace_back<std::initializer_list<Value>>(s);
  }

  void resize(size_type const n) {
    auto const old = size();
    if (n <= old) {
      return;
    }
    for (auto i = (old + kBlockSize - 1U) / kBlockSize * kBlockSize; i < n;
         i += kBlockSize) {
      key_frames_.push_back(static_cast<data_idx_t>(data_.size()));
    }
    has_bucket_.resize(n);
  }

  void add_key(bool const has_bucket) {
    auto const i = size();
    if (i % kBlockSize == 0U) {
      key_frames_.push_back(static_cast<data_idx_t>(data_.size()));
    }
    has_bucket_.resize(i + 1U);
    has_bucket_.set(i, has_bucket);
  }

  data_idx_t data_idx(size_type const i) const {
    if (!has_bucket_.test(i)) {
      return data_idx_t{0U};
    }
    auto const block = i / kBlockSize;
    auto idx = key_frames_[block];
    for (auto w = block * (kBlockSize / kBitsPerBlock); w != i / kBitsPerBlock;
         ++w) {
      idx += static_cast<data_idx_t>(popcount(has_bucket_.blocks_[w]));
    }
    idx += static_cast<data_idx_t>(
        popcount(has_bucket_.blocks_[i / kBitsPerBlock] &
                 ((std::uint64_t{1U} << (i % kBitsPerBlock)) - 1U)));
    return idx;
  }

  const_bucket operator[](Key const k) const {
    return data_[data_idx(static_cast<size_type>(to_idx(k)))];
  }

  const_bucket at(Key const k) const {
    if (static_cast<size_type>(to_idx(k)) >= size()) {
      throw std::out_of_range{"sparse_vecvec::at"};
    }
    return (*this)[k];
  }

  const_iterator begin() const { return {this, 0U, data_idx_t{1U}}; }
  const_iterator end() const { return {this, size(), data_idx_t{0U}}; }
  friend const_iterator begin(basic_sparse_vecvec const& v) {
    return v.begin();
  }
  friend const_iterator end(basic_sparse_vecvec const& v) { return v.end(); }

  size_type size() const { return has_bucket_.size(); }
  bool empty() const { return size() == 0U; }

  bool cista_is_consistent() const {
    constexpr auto const kBlocksPerKeyFrame = kBlockSize / kBitsPerBlock;
    auto const& blocks = has_bucket_.blocks_;
    if (blocks.empty()) {
      return true;
    }
    auto next = std::size_t{1U};
    for (auto i = size_type{0U}; i != blocks.size(); ++i) {
      auto const frame = i / kBlocksPerKeyFrame;
      if (i % kBlocksPerKeyFrame == 0U &&
          (frame >= key_frames_.size() ||
           static_cast<std::size_t>(to_idx(key_frames_[frame])) != next)) {
        return false;
      }
      next +=
          popcount(i + 1U == blocks.size() ? has_bucket_.sanitized_last_block()
                                           : blocks[i]);
    }
    return next <= data_.size();
  }

  BitVec has_bucket_;
  KeyFrames key_frames_;
  Data data_;
};

namespace detail {

template <typename SparseVecVec, typename Buckets>
SparseVecVec make_sparse_vecvec(Buckets const& buckets) {
  auto v = SparseVecVec::with_default({});
  for (auto const& b : buckets) {
    v.emplace_back(b);
  }
  return v;
}

}  // namespace detail

namespace offset {

template <typename K, typename V, typename Data = vecvec<std::uint32_t, V>>
using sparse_vecvec =
    basic_sparse_vecvec<K, V, Data, bitvec, vector<std::uint32_t>>;

template <typename Buckets>
auto make_sparse_vecvec(Buckets const& buckets) {
  return detail::make_sparse_vecvec<sparse_vecvec<
      typename Buckets::key_type, detail::bucket_value_t<Buckets>>>(buckets);
}

}  // namespace offset

namespace raw {

template <typename K, typename V, typename Data = vecvec<std::uint32_t, V>>
using sparse_vecvec =
    basic_sparse_vecvec<K, V, Data, bitvec, vector<std::uint32_t>>;

template <typename Buckets>
auto make_sparse_vecvec(Buckets const& buckets) {
  return detail::make_sparse_vecvec<sparse_vecvec<
      typename Buckets::key_type, detail::bucket_value_t<Buckets>>>(buckets);
}

}  // namespace raw

}  // namespace cista
