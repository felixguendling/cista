// Arrays with many elements. What the library finds out about a type at compile
// time must not take a step per element or per byte: the compiler stops a
// constant evaluation after a number of steps, and a pack with a name per
// element does not compile at all.

#include "doctest.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <tuple>
#include <type_traits>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/equal_to.h"
#include "cista/hashing.h"
#include "cista/serialization.h"
#endif

namespace large {

struct element {  // three bytes of padding
  std::uint8_t a_;
  std::uint32_t b_;
};

struct integers {
  static constexpr auto const padding = false;
  void set(std::size_t const i, std::uint32_t const x) { values_[i] = x; }
  std::uint32_t get(std::size_t const i) const { return values_[i]; }
  static constexpr auto const size = std::size_t{300000U};

  cista::array<std::uint32_t, size> values_;
  std::uint32_t count_;
};

struct elements {
  static constexpr auto const padding = true;
  void set(std::size_t const i, std::uint32_t const x) { elements_[i].b_ = x; }
  std::uint32_t get(std::size_t const i) const { return elements_[i].b_; }
  static constexpr auto const size = std::size_t{100000U};

  cista::array<element, size> elements_;
  std::uint8_t last_;
};

struct listed {
  static constexpr auto const padding = true;
  auto cista_members() { return std::tie(elements_, count_); }
  void set(std::size_t const i, std::uint32_t const x) { elements_[i].b_ = x; }
  std::uint32_t get(std::size_t const i) const { return elements_[i].b_; }
  static constexpr auto const size = std::size_t{50000U};

  cista::array<element, size> elements_;
  std::uint32_t count_;
};

// Not trivially copyable: the compiler cannot be asked for its padding.
struct listed_string {
  static constexpr auto const padding = true;
  auto cista_members() { return std::tie(elements_, name_, count_); }
  auto cista_unlisted_members() { return std::tie(not_listed_); }
  void set(std::size_t const i, std::uint32_t const x) { elements_[i].b_ = x; }
  std::uint32_t get(std::size_t const i) const { return elements_[i].b_; }
  static constexpr auto const size = std::size_t{50000U};

  cista::array<element, size> elements_;
  cista::offset::string name_;
  std::uint32_t count_;
  std::uint8_t not_listed_;
};

#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS

// C-array members.
struct c_bytes {
  static constexpr auto const padding = false;
  void set(std::size_t const i, std::uint32_t const x) {
    bytes_[i] = static_cast<std::uint8_t>(x);
  }
  std::uint32_t get(std::size_t const i) const { return bytes_[i]; }
  static constexpr auto const size = std::size_t{1U} << 20U;

  std::uint8_t bytes_[size];
  std::uint32_t count_;
};

struct c_elements {
  static constexpr auto const padding = true;
  void set(std::size_t const i, std::uint32_t const x) { elements_[i].b_ = x; }
  std::uint32_t get(std::size_t const i) const { return elements_[i].b_; }
  static constexpr auto const size = std::size_t{100000U};

  element elements_[size];
  std::uint8_t last_;
};

struct c_nested {
  static constexpr auto const padding = true;
  void set(std::size_t const i, std::uint32_t const x) {
    rows_[i / 300U][i % 300U].b_ = x;
  }
  std::uint32_t get(std::size_t const i) const {
    return rows_[i / 300U][i % 300U].b_;
  }
  static constexpr auto const size = std::size_t{90000U};

  element rows_[300U][300U];
};

#endif

// An object whose bytes are all `fill`, padding included, before its members
// are set.
template <typename T>
struct filled {
  explicit filled(unsigned char const fill)
      : memory_{new unsigned char[sizeof(T) + alignof(T)]} {
    auto* p = static_cast<void*>(memory_.get());
    auto space = sizeof(T) + alignof(T);
    std::align(alignof(T), sizeof(T), p, space);
    std::memset(p, fill, sizeof(T));
    object_ = new (p) T;  // numbers and arrays of numbers keep their bytes
    for (auto i = std::size_t{0U}; i != T::size; ++i) {
      object_->set(i, static_cast<std::uint32_t>(i * 7U));
    }
    set_rest(*object_);
  }

  static void set_rest(integers& x) { x.count_ = 1U; }
  static void set_rest(elements& x) {
    for (auto& e : x.elements_) {
      e.a_ = 2U;
    }
    x.last_ = 3U;
  }
  static void set_rest(listed& x) {
    for (auto& e : x.elements_) {
      e.a_ = 2U;
    }
    x.count_ = 4U;
  }
  static void set_rest(listed_string& x) {
    for (auto& e : x.elements_) {
      e.a_ = 2U;
    }
    x.name_ = cista::offset::string{"a name that is too long for the object",
                                    cista::offset::string::owning};
    x.count_ = 7U;
    x.not_listed_ = 9U;
  }
#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS
  static void set_rest(c_bytes& x) { x.count_ = 5U; }
  static void set_rest(c_elements& x) {
    for (auto& e : x.elements_) {
      e.a_ = 2U;
    }
    x.last_ = 6U;
  }
  static void set_rest(c_nested& x) {
    for (auto& row : x.rows_) {
      for (auto& e : row) {
        e.a_ = 2U;
      }
    }
  }
#endif

  ~filled() { object_->~T(); }
  filled(filled const&) = delete;
  filled& operator=(filled const&) = delete;

  T& operator*() { return *object_; }
  T* operator->() { return object_; }

  std::unique_ptr<unsigned char[]> memory_;
  T* object_;
};

}  // namespace large

#if CISTA_HAS_REFLECTION

namespace large {

// What decides how a type is saved and compared.
static_assert(!cista::detail::has_padding_v<integers>);
static_assert(cista::detail::has_padding_v<elements>);
static_assert(!cista::detail::has_padding_v<c_bytes>);
static_assert(cista::detail::has_padding_v<c_elements>);
static_assert(cista::detail::has_padding_v<c_nested>);
static_assert(cista::detail::is_bitwise_comparable(^^integers));
static_assert(cista::detail::is_bitwise_comparable(^^c_bytes));
static_assert(!cista::detail::is_bitwise_comparable(^^c_elements));
static_assert(!cista::detail::has_overlap(^^c_elements));
static_assert(!cista::detail::has_overlap(^^c_nested));

// The padding of the object itself: the elements zero their own.
static_assert(cista::detail::direct_padding_v<c_elements>.size() == 1U);
static_assert(cista::detail::direct_padding_v<c_elements>[0].offset_ ==
              offsetof(c_elements, last_) + 1U);
static_assert(cista::detail::direct_padding_v<c_bytes>.size() == 0U);

// A list of all padding would have an entry per element.
static_assert(!cista::detail::lists_padding_v<listed_string>);
static_assert(!cista::detail::lists_padding_v<c_elements>);
static_assert(cista::detail::lists_padding_v<c_bytes>);
static_assert(cista::detail::lists_padding_v<element>);

using save_t = cista::serialization_context<cista::buf<cista::byte_buf>,
                                            cista::mode::NONE>;
#if !defined(CISTA_NO_VERBATIM)
static_assert(cista::detail::ser_verbatim_v<save_t, integers>);
static_assert(cista::detail::ser_verbatim_v<save_t, c_bytes>);
static_assert(cista::detail::ser_verbatim_v<save_t, c_elements>);
#endif

}  // namespace large

#endif

TEST_CASE_TEMPLATE_DEFINE("large arrays are compared, hashed, saved and loaded",
                          T, large_array_types) {
  auto a = large::filled<T>{0xAAU};
  auto b = large::filled<T>{0x55U};  // the same value, other padding

  CHECK(cista::equal_to<T>{}(*a, *b));
  CHECK(cista::hashing<T>{}(*a) == cista::hashing<T>{}(*b));

  auto const buf = cista::serialize(*a);
  auto const* l = cista::deserialize<T, cista::mode::DEEP_CHECK>(buf);
  CHECK(cista::equal_to<T>{}(*l, *a));
  CHECK(l->get(T::size - 1U) == a->get(T::size - 1U));

  // Bytes that carry no data are zero: both objects give the same buffer.
  auto const za = cista::serialize<cista::mode::ZERO_PADDING>(*a);
  auto const zb = cista::serialize<cista::mode::ZERO_PADDING>(*b);
  CHECK(za == zb);
  if (T::padding) {
    CHECK(cista::serialize(*a) != cista::serialize(*b));
  } else {
    CHECK(buf == cista::serialize(*b));
  }
  CHECK(cista::equal_to<T>{}(
      *cista::deserialize<T, cista::mode::ZERO_PADDING>(za), *a));

  // The last element is seen.
  b->set(T::size - 1U, 1U);
  CHECK(!cista::equal_to<T>{}(*a, *b));
  CHECK(cista::hashing<T>{}(*a) != cista::hashing<T>{}(*b));
  CHECK(za != cista::serialize<cista::mode::ZERO_PADDING>(*b));
}

TEST_CASE_TEMPLATE_INVOKE(large_array_types, large::integers, large::elements,
                          large::listed, large::listed_string);
#if CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS
TEST_CASE_TEMPLATE_INVOKE(large_array_types, large::c_bytes, large::c_elements,
                          large::c_nested);
#endif

TEST_CASE("large arrays: ZERO_PADDING zeros the padding of every element") {
  using T = large::listed_string;
  auto a = large::filled<T>{0xAAU};
  auto const buf = cista::serialize<cista::mode::ZERO_PADDING>(*a);
  auto const* l = cista::deserialize<T, cista::mode::ZERO_PADDING>(buf);
  CHECK(l->name_ == a->name_);
  CHECK(l->count_ == 7U);
  CHECK(l->not_listed_ == 9U);  // not listed, but not padding

  auto const* const bytes = reinterpret_cast<std::uint8_t const*>(l);
  auto stray = std::size_t{0U};
  for (auto i = std::size_t{0U}; i != T::size; ++i) {
    for (auto j = std::size_t{1U}; j != offsetof(large::element, b_); ++j) {
      stray +=
          bytes[offsetof(T, elements_) + i * sizeof(large::element) + j] != 0U;
    }
  }
  CHECK(stray == 0U);
  for (auto i = offsetof(T, not_listed_) + 1U; i != sizeof(T); ++i) {
    CHECK(bytes[i] == 0U);
  }

#if CISTA_HAS_REFLECTION
  // Found at run time, the list is the one that the layout model gives for a
  // type that is small enough.
  struct small {
    large::element elements_[3];
    cista::offset::string name_;
    std::uint8_t last_;
  };
  static_assert(cista::detail::lists_padding_v<small>);
  auto const at_run_time = cista::detail::find_padding_by_layout<small>();
  auto const& listed = cista::detail::padding_v<small>;
  REQUIRE(at_run_time.size() == listed.size());
  for (auto i = std::size_t{0U}; i != listed.size(); ++i) {
    CHECK(at_run_time[i].offset_ == listed[i].offset_);
    CHECK(at_run_time[i].size_ == listed[i].size_);
  }
  CHECK(cista::detail::padding_bytes<T>().size() == T::size + 1U);
#endif
}
