#pragma once

#include <algorithm>
#include <iterator>
#include <limits>

#include "cista/strong.h"
#include "cista/verify.h"

namespace cista {

template <typename Index, typename Paged, typename Key>
struct paged_vecvec {
  using key_type = Key;
  using index_t = Index;
  using data_t = Paged;

  using page_t = typename Paged::page_t;
  using size_type = typename Paged::size_type;
  using data_value_type = typename Paged::value_type;

  template <bool IsIterator>
  struct basic_const_bucket final {
    using size_type = typename Paged::size_type;
    using data_value_type = typename Paged::value_type;

    using value_type = data_value_type;
    using iterator = typename Paged::const_iterator;
    using const_iterator = typename Paged::const_iterator;
    using reference = typename Paged::const_reference;
    using const_reference = typename Paged::const_reference;

    using iterator_category = std::random_access_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using pointer = std::add_pointer_t<value_type>;

    basic_const_bucket(paged_vecvec const* pv, Key const i) : pv_{pv}, i_{i} {}

    template <typename T = std::decay_t<data_value_type>,
              typename = std::enable_if_t<std::is_same_v<T, char>>>
    std::string_view view() const {
      return std::string_view{begin(), size()};
    }

    const_iterator begin() const { return pv_->data(i_); }
    const_iterator end() const { return pv_->data(i_) + size(); }
    friend const_iterator begin(basic_const_bucket const& b) {
      return b.begin();
    }
    friend const_iterator end(basic_const_bucket const& b) { return b.end(); }

    value_type const& operator[](std::size_t const i) const {
      assert(i < size());
      return *(begin() + i);
    }

    value_type const& at(std::size_t const i) const {
      verify(i < size(), "paged_vecvec: const_bucket::at: index out of range");
      return *(begin() + i);
    }

    value_type& at(std::size_t const i) {
      verify(i < size(), "paged_vecvec: const_bucket::at: index out of range");
      return *(begin() + i);
    }

    value_type const& front() const {
      assert(!empty());
      return (*this)[0];
    }

    value_type const& back() const {
      assert(!empty());
      return (*this)[size() - 1U];
    }

    basic_const_bucket<false> operator*() const { return {pv_, i_}; }

    size_type size() const { return pv_->page(i_).size_; }
    bool empty() const { return size() == 0U; }

    friend bool operator==(basic_const_bucket const& a,
                           basic_const_bucket const& b) {
      if constexpr (IsIterator) {
        assert(a.pv_ == b.pv_);
        return a.i_ == b.i_;
      } else {
        return std::equal(a.begin(), a.end(), b.begin(), b.end());
      }
    }

    friend bool operator!=(basic_const_bucket const& a,
                           basic_const_bucket const& b) {
      return !(a == b);
    }

    basic_const_bucket& operator++() {
      ++i_;
      return *this;
    }
    basic_const_bucket& operator--() {
      --i_;
      return *this;
    }
    basic_const_bucket<false> operator*() { return {pv_, i_}; }
    basic_const_bucket& operator+=(difference_type const n) {
      i_ += static_cast<base_t<Key>>(n);
      return *this;
    }
    basic_const_bucket& operator-=(difference_type const n) {
      i_ -= static_cast<base_t<Key>>(n);
      return *this;
    }
    basic_const_bucket operator+(difference_type const n) const {
      auto tmp = *this;
      tmp += n;
      return tmp;
    }
    basic_const_bucket operator-(difference_type const n) const {
      auto tmp = *this;
      tmp -= n;
      return tmp;
    }
    friend difference_type operator-(basic_const_bucket const& a,
                                     basic_const_bucket const& b) {
      assert(a.pv_ == b.pv_);
      return static_cast<difference_type>(to_idx(a.i_)) -
             static_cast<difference_type>(to_idx(b.i_));
    }

  private:
    paged_vecvec const* pv_;
    Key i_;
  };

  template <bool IsIterator>
  struct basic_bucket final {
    using size_type = typename Paged::size_type;
    using index_value_type = typename Paged::page_t;
    using data_value_type = typename Paged::value_type;

    using value_type = data_value_type;
    using iterator = typename Paged::iterator;
    using const_iterator = typename Paged::iterator;
    using reference = typename Paged::reference;
    using const_reference = typename Paged::const_reference;

    using iterator_category = std::random_access_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using pointer = std::add_pointer_t<value_type>;

    basic_bucket(paged_vecvec* pv, Key const i) : pv_{pv}, i_{i} {}

    value_type& front() {
      assert(!empty());
      return (*this)[0];
    }

    value_type& back() {
      assert(!empty());
      return (*this)[size() - 1U];
    }

    value_type const& front() const {
      assert(!empty());
      return (*this)[0];
    }

    value_type const& back() const {
      assert(!empty());
      return (*this)[size() - 1U];
    }

    void push_back(data_value_type const& x) {
      auto const copy = x;
      auto& p = pv_->page(i_);
      p = pv_->paged_.resize_page(p, p.size_ + 1U);
      (*this)[size() - 1U] = copy;
    }

    template <typename... Ts>
    void emplace_back(Ts... args) {
      push_back(data_value_type{std::forward<Ts>(args)...});
    }

    template <typename Arg>
    iterator insert(iterator const it, Arg&& el) {
      auto const old_offset = std::distance(begin(), it);
      auto const old_size = size();
      push_back(data_value_type{el});
      std::rotate(begin() + old_offset, begin() + old_size, end());
      return begin() + old_offset;
    }

    template <typename T = std::decay_t<data_value_type>,
              typename = std::enable_if_t<std::is_same_v<T, char>>>
    std::string_view view() const {
      return std::string_view{begin(), static_cast<std::size_t>(size())};
    }

    iterator begin() { return pv_->data(i_); }
    iterator end() { return pv_->data(i_) + size(); }
    const_iterator begin() const { return pv_->data(i_); }
    const_iterator end() const { return pv_->data(i_) + size(); }
    friend iterator begin(basic_bucket const& b) { return b.begin(); }
    friend iterator end(basic_bucket const& b) { return b.end(); }
    friend iterator begin(basic_bucket& b) { return b.begin(); }
    friend iterator end(basic_bucket& b) { return b.end(); }

    value_type& operator[](std::size_t const i) {
      assert(i < size());
      return *(begin() + i);
    }

    value_type const& operator[](std::size_t const i) const {
      assert(i < size());
      return *(begin() + i);
    }

    value_type const& at(std::size_t const i) const {
      verify(i < size(), "bucket::at: index out of range");
      return *(begin() + i);
    }

    value_type& at(std::size_t const i) {
      verify(i < size(), "bucket::at: index out of range");
      return *(begin() + i);
    }

    basic_bucket<false> operator*() const { return {pv_, i_}; }

    operator basic_const_bucket<IsIterator>() const { return {pv_, i_}; }

    size_type size() const { return pv_->page(i_).size_; }
    bool empty() const { return size() == 0U; }

    friend bool operator==(basic_bucket const& a, basic_bucket const& b) {
      if constexpr (IsIterator) {
        assert(a.pv_ == b.pv_);
        return a.i_ == b.i_;
      } else {
        return std::equal(a.begin(), a.end(), b.begin(), b.end());
      }
    }

    friend bool operator!=(basic_bucket const& a, basic_bucket const& b) {
      return !(a == b);
    }

    basic_bucket& operator++() {
      ++i_;
      return *this;
    }
    basic_bucket& operator--() {
      --i_;
      return *this;
    }
    basic_bucket<false> operator*() { return {pv_, i_}; }
    basic_bucket& operator+=(difference_type const n) {
      i_ += static_cast<base_t<Key>>(n);
      return *this;
    }
    basic_bucket& operator-=(difference_type const n) {
      i_ -= static_cast<base_t<Key>>(n);
      return *this;
    }
    basic_bucket operator+(difference_type const n) const {
      auto tmp = *this;
      tmp += n;
      return tmp;
    }
    basic_bucket operator-(difference_type const n) const {
      auto tmp = *this;
      tmp -= n;
      return tmp;
    }
    friend difference_type operator-(basic_bucket const& a,
                                     basic_bucket const& b) {
      assert(a.pv_ == b.pv_);
      return static_cast<difference_type>(to_idx(a.i_)) -
             static_cast<difference_type>(to_idx(b.i_));
    }

  private:
    page_t page() { return pv_->page(i_); }
    pointer data() { pv_->data(i_); }

    paged_vecvec* pv_;
    Key i_;
  };

  using bucket = basic_bucket<false>;
  using const_bucket = basic_const_bucket<false>;
  using value_type = bucket;
  using iterator = basic_bucket<true>;
  using const_iterator = basic_const_bucket<true>;

  bucket operator[](Key const i) { return {this, i}; }
  const_bucket operator[](Key const i) const { return {this, i}; }

  page_t& page(Key const i) { return idx_[to_idx(i)]; }
  page_t const& page(Key const i) const { return idx_[to_idx(i)]; }

  data_value_type const* data(Key const i) const {
    return data(idx_[to_idx(i)]);
  }
  data_value_type* data(Key const i) { return data(idx_[to_idx(i)]); }
  data_value_type const* data(page_t const& p) const { return paged_.data(p); }
  data_value_type* data(page_t const& p) { return paged_.data(p); }

  const_bucket at(Key const i) const {
    verify(to_idx(i) < idx_.size(), "paged_vecvec::at: index out of range");
    return operator[](i);
  }

  bucket at(Key const i) {
    verify(to_idx(i) < idx_.size(), "paged_vecvec::at: index out of range");
    return operator[](i);
  }

  bucket front() { return at(Key{0}); }
  bucket back() { return at(Key{size() - 1}); }

  const_bucket front() const { return at(Key{0}); }
  const_bucket back() const { return at(Key{size() - 1}); }

  base_t<Key> size() const { return idx_.size(); }
  bool empty() const { return idx_.empty(); }

  iterator begin() { return {this, Key{0}}; }
  iterator end() { return {this, Key{size()}}; }
  const_iterator begin() const { return {this, Key{0}}; }
  const_iterator end() const { return {this, Key{size()}}; }

  friend iterator begin(paged_vecvec& m) { return m.begin(); }
  friend iterator end(paged_vecvec& m) { return m.end(); }
  friend const_iterator begin(paged_vecvec const& m) { return m.begin(); }
  friend const_iterator end(paged_vecvec const& m) { return m.end(); }

  template <typename Container,
            typename = std::enable_if_t<std::is_convertible_v<
                decltype(*std::declval<Container>().begin()), data_value_type>>>
  void emplace_back(Container&& bucket) {
    auto const p = create_page(bucket);
    idx_.emplace_back(p);
  }

  template <typename X>
  std::enable_if_t<std::is_convertible_v<std::decay_t<X>, data_value_type>>
  emplace_back(std::initializer_list<X>&& x) {
    emplace_back(x);
  }

  void emplace_back() {
    emplace_back(std::initializer_list<data_value_type>{});
  }

  void emplace_back_empty() { idx_.emplace_back(paged_.create_page(0U)); }

  template <typename T = data_value_type,
            typename = std::enable_if_t<std::is_convertible_v<T, char const>>>
  void emplace_back(char const* s) {
    return emplace_back(std::string_view{s});
  }

  template <typename Container,
            typename = std::enable_if_t<std::is_convertible_v<
                decltype(*std::declval<Container>().begin()), data_value_type>>>
  void insert(Key const& k, Container&& bucket) {
    auto const p = create_page(bucket);
    idx_.insert(idx_.begin() + to_idx(k), p);
  }

  void resize(size_type const size) {
    for (auto i = size; i < idx_.size(); ++i) {
      paged_.free_page(idx_[i]);
    }
    idx_.resize(size);
  }

  void clear() {
    paged_.clear();
    idx_.clear();
  }

  template <typename Container>
  page_t create_page(Container& bucket) {
    using page_size_type = typename Paged::page_size_type;
    verify(bucket.size() <= std::numeric_limits<page_size_type>::max(),
           "paged_vecvec: bucket too large");
    auto const p =
        paged_.create_page(static_cast<page_size_type>(bucket.size()));
    paged_.copy(p, std::begin(bucket), std::end(bucket));
    return p;
  }

  bool cista_is_consistent() const {
    return std::all_of(std::begin(idx_), std::end(idx_), [&](page_t const& p) {
      return p.start_ <= paged_.data_.size() &&
             p.size_ <= paged_.data_.size() - p.start_;
    });
  }

  Paged paged_;
  Index idx_;
};

}  // namespace cista