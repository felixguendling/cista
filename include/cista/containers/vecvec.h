#pragma once

#include <cassert>
#include <algorithm>
#include <iterator>
#include <type_traits>
#include <vector>

#include "cista/char_traits.h"
#include "cista/const_iterator.h"
#include "cista/containers/vector.h"
#include "cista/gpu_compat.h"
#include "cista/is_valid_index.h"
#include "cista/type_traits.h"
#include "cista/verify.h"

namespace cista {

template <typename Key, typename DataVec, typename IndexVec>
struct basic_vecvec {
  using key = Key;
  using key_type = Key;
  using data_value_type = typename DataVec::value_type;
  using index_value_type = typename IndexVec::value_type;

  template <bool IsIterator>
  struct basic_bucket final {
    using value_type = data_value_type;
    using iterator = typename DataVec::iterator;
    using const_iterator = const_iterator_t<DataVec>;

    using iterator_category = std::random_access_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using pointer = std::add_pointer_t<value_type>;
    using reference = basic_bucket<false>;

    CISTA_GPU_COMPAT basic_bucket(basic_vecvec* map, index_value_type const i)
        : map_{map}, i_{to_idx(i)} {}

    friend CISTA_GPU_COMPAT data_value_type* data(basic_bucket b) {
      return &b[0];
    }
    friend CISTA_GPU_COMPAT index_value_type size(basic_bucket b) {
      return b.size();
    }

    CISTA_GPU_COMPAT data_value_type const* data() const {
      return empty() ? nullptr : &front();
    }

    template <typename T = std::decay_t<data_value_type>,
              typename = std::enable_if_t<std::is_trivially_copyable_v<T>>>
    std::basic_string_view<T, char_traits<T>> view() const {
      return {begin(), size()};
    }

    CISTA_GPU_COMPAT value_type& front() {
      assert(!empty());
      return operator[](0);
    }

    CISTA_GPU_COMPAT value_type& back() {
      assert(!empty());
      return operator[](size() - 1U);
    }

    CISTA_GPU_COMPAT value_type const& front() const {
      assert(!empty());
      return operator[](0);
    }

    CISTA_GPU_COMPAT value_type const& back() const {
      assert(!empty());
      return operator[](size() - 1U);
    }

    CISTA_GPU_COMPAT bool empty() const { return begin() == end(); }

    template <typename Args>
    void push_back(Args&& args) {
      to_index<index_value_type>(map_->data_.size(), 1U);
      map_->data_.insert(std::next(std::begin(map_->data_), bucket_end_idx()),
                         std::forward<Args>(args));
      for (auto i = i_ + 1U; i != map_->bucket_starts_.size(); ++i) {
        ++map_->bucket_starts_[i];
      }
    }

    void grow(std::size_t const n, value_type const& value = value_type{}) {
      verify(n >= size(), "bucket::grow: new size < old size");
      auto const growth = n - size();
      to_index<index_value_type>(map_->data_.size(), growth);

      map_->data_.insert(
          std::next(std::begin(map_->data_), bucket_end_idx()),
          static_cast<typename decltype(map_->data_)::size_type>(growth),
          value);
      for (auto i = i_ + 1U; i != map_->bucket_starts_.size(); ++i) {
        map_->bucket_starts_[i] += growth;
      }
    }

    CISTA_GPU_COMPAT value_type& operator[](std::size_t const i) {
      assert(is_inside_bucket(i));
      return map_->data_[to_idx(map_->bucket_starts_[i_] + i)];
    }

    CISTA_GPU_COMPAT value_type const& operator[](std::size_t const i) const {
      assert(is_inside_bucket(i));
      return map_->data_[to_idx(map_->bucket_starts_[i_] + i)];
    }

    CISTA_GPU_COMPAT value_type const& at(std::size_t const i) const {
      verify(i < size(), "bucket::at: index out of range");
      return *(begin() + i);
    }

    CISTA_GPU_COMPAT value_type& at(std::size_t const i) {
      verify(i < size(), "bucket::at: index out of range");
      return *(begin() + i);
    }

    CISTA_GPU_COMPAT std::size_t size() const {
      return bucket_end_idx() - bucket_begin_idx();
    }
    CISTA_GPU_COMPAT iterator begin() {
      return map_->data_.begin() + bucket_begin_idx();
    }
    CISTA_GPU_COMPAT iterator end() {
      return map_->data_.begin() + bucket_end_idx();
    }
    CISTA_GPU_COMPAT const_iterator begin() const {
      return map_->data_.begin() + bucket_begin_idx();
    }
    CISTA_GPU_COMPAT const_iterator end() const {
      return map_->data_.begin() + bucket_end_idx();
    }
    CISTA_GPU_COMPAT friend iterator begin(basic_bucket b) { return b.begin(); }
    CISTA_GPU_COMPAT friend iterator end(basic_bucket b) { return b.end(); }

    friend bool operator==(basic_bucket const& a, basic_bucket const& b) {
      if constexpr (IsIterator) {
        assert(a.map_ == b.map_);
        return a.i_ == b.i_;
      } else {
        return std::equal(a.begin(), a.end(), b.begin(), b.end());
      }
    }
    friend bool operator!=(basic_bucket const& a, basic_bucket const& b) {
      return !(a == b);
    }
    CISTA_GPU_COMPAT basic_bucket& operator++() {
      ++i_;
      return *this;
    }
    CISTA_GPU_COMPAT basic_bucket& operator--() {
      --i_;
      return *this;
    }
    CISTA_GPU_COMPAT basic_bucket<false> operator*() const {
      return {map_, i_};
    }
    CISTA_GPU_COMPAT basic_bucket& operator+=(difference_type const n) {
      i_ += static_cast<index_value_type>(n);
      return *this;
    }
    CISTA_GPU_COMPAT basic_bucket& operator-=(difference_type const n) {
      i_ -= static_cast<index_value_type>(n);
      return *this;
    }
    CISTA_GPU_COMPAT basic_bucket operator+(difference_type const n) const {
      auto tmp = *this;
      tmp += n;
      return tmp;
    }
    CISTA_GPU_COMPAT basic_bucket operator-(difference_type const n) const {
      auto tmp = *this;
      tmp -= n;
      return tmp;
    }
    CISTA_GPU_COMPAT friend difference_type operator-(basic_bucket const& a,
                                                      basic_bucket const& b) {
      assert(a.map_ == b.map_);
      return static_cast<difference_type>(to_idx(a.i_)) -
             static_cast<difference_type>(to_idx(b.i_));
    }

  private:
    CISTA_GPU_COMPAT index_value_type bucket_begin_idx() const {
      return map_->empty() ? index_value_type{}
                           : to_idx(map_->bucket_starts_[i_]);
    }
    CISTA_GPU_COMPAT index_value_type bucket_end_idx() const {
      return map_->empty() ? index_value_type{}
                           : to_idx(map_->bucket_starts_[i_ + 1U]);
    }
    CISTA_GPU_COMPAT bool is_inside_bucket(std::size_t const i) const {
      return bucket_begin_idx() + i < bucket_end_idx();
    }

    basic_vecvec* map_;
    index_value_type i_;
  };

  template <bool IsIterator>
  struct basic_const_bucket final {
    using value_type = data_value_type;
    using iterator = const_iterator_t<DataVec>;
    using const_iterator = iterator;

    using iterator_category = std::random_access_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using pointer = std::add_pointer_t<value_type>;
    using reference = std::add_lvalue_reference<value_type>;

    CISTA_GPU_COMPAT basic_const_bucket(basic_vecvec const* map,
                                        index_value_type const i)
        : map_{map}, i_{to_idx(i)} {}

    friend CISTA_GPU_COMPAT data_value_type const* data(basic_const_bucket b) {
      return b.data();
    }
    friend CISTA_GPU_COMPAT index_value_type size(basic_const_bucket b) {
      return b.size();
    }

    CISTA_GPU_COMPAT data_value_type const* data() const {
      return empty() ? nullptr : &front();
    }

    template <typename T = std::decay_t<data_value_type>,
              typename = std::enable_if_t<std::is_trivially_copyable_v<T>>>
    std::basic_string_view<T, char_traits<T>> view() const {
      return {begin(), size()};
    }

    CISTA_GPU_COMPAT value_type const& front() const {
      assert(!empty());
      return operator[](0);
    }

    CISTA_GPU_COMPAT value_type const& back() const {
      assert(!empty());
      return operator[](size() - 1U);
    }

    CISTA_GPU_COMPAT bool empty() const { return begin() == end(); }

    CISTA_GPU_COMPAT value_type const& at(std::size_t const i) const {
      verify(i < size(), "bucket::at: index out of range");
      return *(begin() + i);
    }

    CISTA_GPU_COMPAT value_type const& operator[](std::size_t const i) const {
      assert(is_inside_bucket(i));
      return map_->data_[map_->bucket_starts_[i_] + i];
    }

    CISTA_GPU_COMPAT index_value_type size() const {
      return static_cast<index_value_type>(bucket_end_idx() -
                                           bucket_begin_idx());
    }
    CISTA_GPU_COMPAT const_iterator begin() const {
      return map_->data_.begin() + bucket_begin_idx();
    }
    CISTA_GPU_COMPAT const_iterator end() const {
      return map_->data_.begin() + bucket_end_idx();
    }
    friend CISTA_GPU_COMPAT const_iterator begin(basic_const_bucket const& b) {
      return b.begin();
    }
    friend CISTA_GPU_COMPAT const_iterator end(basic_const_bucket const& b) {
      return b.end();
    }

    std::reverse_iterator<const_iterator> rbegin() const {
      return std::reverse_iterator{begin() + size()};
    }
    std::reverse_iterator<const_iterator> rend() const {
      return std::reverse_iterator{begin()};
    }

    friend bool operator==(basic_const_bucket const& a,
                           basic_const_bucket const& b) {
      if constexpr (IsIterator) {
        assert(a.map_ == b.map_);
        return a.i_ == b.i_;
      } else {
        return std::equal(a.begin(), a.end(), b.begin(), b.end());
      }
    }
    friend bool operator!=(basic_const_bucket const& a,
                           basic_const_bucket const& b) {
      return !(a == b);
    }
    CISTA_GPU_COMPAT basic_const_bucket& operator++() {
      ++i_;
      return *this;
    }
    CISTA_GPU_COMPAT basic_const_bucket& operator--() {
      --i_;
      return *this;
    }
    CISTA_GPU_COMPAT basic_const_bucket<false> operator*() const {
      return {map_, i_};
    }
    CISTA_GPU_COMPAT basic_const_bucket& operator+=(difference_type const n) {
      i_ += static_cast<index_value_type>(n);
      return *this;
    }
    CISTA_GPU_COMPAT basic_const_bucket& operator-=(difference_type const n) {
      i_ -= static_cast<index_value_type>(n);
      return *this;
    }
    CISTA_GPU_COMPAT basic_const_bucket
    operator+(difference_type const n) const {
      auto tmp = *this;
      tmp += n;
      return tmp;
    }
    CISTA_GPU_COMPAT basic_const_bucket
    operator-(difference_type const n) const {
      auto tmp = *this;
      tmp -= n;
      return tmp;
    }
    friend CISTA_GPU_COMPAT difference_type
    operator-(basic_const_bucket const& a, basic_const_bucket const& b) {
      assert(a.map_ == b.map_);
      return static_cast<difference_type>(to_idx(a.i_)) -
             static_cast<difference_type>(to_idx(b.i_));
    }

  private:
    CISTA_GPU_COMPAT std::size_t bucket_begin_idx() const {
      return to_idx(map_->bucket_starts_.data()[i_]);
    }
    CISTA_GPU_COMPAT std::size_t bucket_end_idx() const {
      return to_idx(map_->bucket_starts_.data()[i_ + 1]);
    }
    CISTA_GPU_COMPAT bool is_inside_bucket(std::size_t const i) const {
      return bucket_begin_idx() + i < bucket_end_idx();
    }

    basic_vecvec const* map_;
    index_value_type i_;
  };

  using bucket = basic_bucket<false>;
  using const_bucket = basic_const_bucket<false>;
  using value_type = bucket;
  using iterator = basic_bucket<true>;
  using const_iterator = basic_const_bucket<true>;

  CISTA_GPU_COMPAT bucket operator[](Key const i) {
    return bucket{this, to_idx(i)};
  }
  CISTA_GPU_COMPAT const_bucket operator[](Key const i) const {
    return const_bucket{this, to_idx(i)};
  }

  CISTA_GPU_COMPAT const_bucket at(Key const i) const {
    verify(to_idx(i) < size(), "basic_vecvec::at: index out of range");
    return {this, to_idx(i)};
  }

  CISTA_GPU_COMPAT bucket at(Key const i) {
    verify(to_idx(i) < size(), "basic_vecvec::at: index out of range");
    return {this, to_idx(i)};
  }

  CISTA_GPU_COMPAT bucket front() { return at(Key{0}); }
  CISTA_GPU_COMPAT bucket back() { return at(Key{size() - 1}); }

  CISTA_GPU_COMPAT const_bucket front() const { return at(Key{0}); }
  CISTA_GPU_COMPAT const_bucket back() const { return at(Key{size() - 1}); }

  CISTA_GPU_COMPAT index_value_type size() const {
    return static_cast<index_value_type>(empty() ? 0U
                                                 : bucket_starts_.size() - 1U);
  }
  CISTA_GPU_COMPAT bool empty() const { return bucket_starts_.empty(); }

  void clear() {
    bucket_starts_.clear();
    data_.clear();
  }

  template <typename Container,
            typename = std::enable_if_t<std::is_convertible_v<
                decltype(*std::declval<Container>().begin()), data_value_type>>>
  void emplace_back(Container&& bucket) {
    if (bucket_starts_.empty()) {
      bucket_starts_.emplace_back(index_value_type{0U});
    }
    if constexpr (std::is_same_v<std::decay_t<Container>,
                                 basic_bucket<false>> ||
                  std::is_same_v<std::decay_t<Container>,
                                 basic_const_bucket<false>>) {
      data_.reserve(static_cast<typename DataVec::size_type>(data_.size() +
                                                             bucket.size()));
    }
    if constexpr (is_owning_rvalue_v<Container>) {
      data_.insert(std::end(data_),  //
                   std::make_move_iterator(std::begin(bucket)),
                   std::make_move_iterator(std::end(bucket)));
    } else {
      data_.insert(std::end(data_), std::begin(bucket), std::end(bucket));
    }
    bucket_starts_.emplace_back(to_index<index_value_type>(data_.size()));
  }

  bucket add_back_sized(std::size_t const bucket_size) {
    if (bucket_starts_.empty()) {
      bucket_starts_.emplace_back(index_value_type{0U});
    }
    auto const end = to_index<index_value_type>(data_.size(), bucket_size);
    data_.resize(
        to_index<typename DataVec::size_type>(data_.size(), bucket_size));
    bucket_starts_.emplace_back(end);
    return at(Key{size() - 1U});
  }

  template <typename X>
  std::enable_if_t<std::is_convertible_v<std::decay_t<X>, data_value_type>>
  emplace_back(std::initializer_list<X>&& x) {
    if (bucket_starts_.empty()) {
      bucket_starts_.emplace_back(index_value_type{0U});
    }
    bucket_starts_.emplace_back(
        to_index<index_value_type>(data_.size(), x.size()));
    data_.insert(std::end(data_),  //
                 std::make_move_iterator(std::begin(x)),
                 std::make_move_iterator(std::end(x)));
  }

  template <typename T = data_value_type,
            typename = std::enable_if_t<std::is_convertible_v<T, char const>>>
  void emplace_back(char const* s) {
    return emplace_back(std::string_view{s});
  }

  void resize(std::size_t const new_size) {
    auto const old_size = bucket_starts_.size();
    bucket_starts_.resize(
        static_cast<typename IndexVec::size_type>(new_size + 1U));
    for (auto i = old_size; i < new_size + 1U; ++i) {
      bucket_starts_[i] = to_index<index_value_type>(data_.size());
    }
    auto const data_size = static_cast<typename DataVec::size_type>(
        to_idx(*(std::end(bucket_starts_) - 1)));
    if constexpr (std::is_default_constructible_v<data_value_type>) {
      data_.resize(data_size);
    } else {
      data_.erase(std::begin(data_) + data_size, std::end(data_));
    }
  }

  CISTA_GPU_COMPAT
  iterator begin() { return iterator{this, 0U}; }
  CISTA_GPU_COMPAT
  iterator end() { return iterator{this, size()}; }
  CISTA_GPU_COMPAT
  const_iterator begin() const { return const_iterator{this, 0U}; }
  CISTA_GPU_COMPAT
  const_iterator end() const { return const_iterator{this, size()}; }

  CISTA_GPU_COMPAT
  friend iterator begin(basic_vecvec& m) { return m.begin(); }
  CISTA_GPU_COMPAT
  friend iterator end(basic_vecvec& m) { return m.end(); }
  CISTA_GPU_COMPAT
  friend const_iterator begin(basic_vecvec const& m) { return m.begin(); }
  CISTA_GPU_COMPAT
  friend const_iterator end(basic_vecvec const& m) { return m.end(); }

  bool cista_is_consistent() const {
    return is_valid_index(bucket_starts_, data_.size());
  }

  DataVec data_;
  IndexVec bucket_starts_;
};

namespace detail {

template <typename Buckets>
using bucket_value_t = std::decay_t<decltype(*std::begin(
    *std::begin(std::declval<Buckets const&>())))>;

template <typename VecVec, typename Buckets>
VecVec make_vecvec(Buckets const& buckets) {
  using size_type = typename VecVec::index_value_type;
  auto n_buckets = size_type{0U};
  auto n_entries = size_type{0U};
  for (auto const& b : buckets) {
    ++n_buckets;
    n_entries += static_cast<size_type>(b.size());
  }
  auto v = VecVec{};
  v.bucket_starts_.reserve(n_buckets + 1U);
  v.data_.reserve(n_entries);
  for (auto const& b : buckets) {
    v.emplace_back(b);
  }
  return v;
}

}  // namespace detail

namespace offset {

template <typename K, typename V, typename SizeType = base_t<K>>
using vecvec = basic_vecvec<K, vector<V>, vector<SizeType>>;

template <typename Key = void, typename Buckets>
auto make_vecvec(Buckets const& buckets) {
  if constexpr (std::is_void_v<Key>) {
    return make_vecvec<typename Buckets::key_type>(buckets);
  } else {
    return detail::make_vecvec<vecvec<Key, detail::bucket_value_t<Buckets>>>(
        buckets);
  }
}

}  // namespace offset

namespace raw {

template <typename K, typename V, typename SizeType = base_t<K>>
using vecvec = basic_vecvec<K, vector<V>, vector<SizeType>>;

template <typename Key = void, typename Buckets>
auto make_vecvec(Buckets const& buckets) {
  if constexpr (std::is_void_v<Key>) {
    return make_vecvec<typename Buckets::key_type>(buckets);
  } else {
    return detail::make_vecvec<vecvec<Key, detail::bucket_value_t<Buckets>>>(
        buckets);
  }
}

}  // namespace raw

}  // namespace cista
