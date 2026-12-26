#pragma once

#include "cista/containers.h"
#include "cista/decay.h"
#include "cista/hash.h"
#include "cista/indexed.h"
#include "cista/reflection/to_tuple.h"
#include "cista/type_hash/hashed_members.h"
#include "cista/type_hash/type_name.h"

namespace cista {

template <typename T>
constexpr hash_t static_type2str_hash() noexcept {
  return hash_combine(hash(type_str<decay_t<T>>()), sizeof(T));
}

// The keys added so far, numbered in the order in which they were added.
template <typename K, typename V, std::size_t Size>
struct count_map {
  constexpr std::pair<V, bool> add(K const k) noexcept {
    auto const* const it = find(k);
    auto const inserted = it == end();
    auto const number = static_cast<V>(it - begin());
    if (inserted) {
      keys_[size_++] = k;
    }
    return {number, inserted};
  }

  constexpr K const* find(K const k) const noexcept {
    auto const* it = begin();
    while (it != end() && *it != k) {
      ++it;
    }
    return it;
  }

  constexpr K const* begin() const noexcept { return keys_; }
  constexpr K const* end() const noexcept { return keys_ + size_; }

  std::size_t size_{0U};
  K keys_[Size]{};  // Not std::array: compilers copy it element by element
};

template <std::size_t NMaxTypes>
struct hash_data {
  constexpr hash_data combine(hash_t const h) const noexcept {
    hash_data r;
    r.done_ = done_;
    r.h_ = hash_combine(h_, h);
    return r;
  }
  count_map<hash_t, unsigned, NMaxTypes> done_;
  hash_t h_{BASE_HASH};
};

template <typename T>
constexpr T* null() noexcept {
  return static_cast<T*>(nullptr);
}

template <typename T, std::size_t NMaxTypes>
constexpr hash_data<NMaxTypes> static_type_hash(T const*,
                                                hash_data<NMaxTypes>) noexcept;

// (An array that the C++17 backend accepts is hashed as a pointer.)
template <std::size_t NMaxTypes, typename... Ts>
constexpr auto hash_type_list(detail::type_list<Ts...>,
                              hash_data<NMaxTypes> h) noexcept {
  ((h = static_type_hash(null<std::decay_t<Ts>>(), h)), ...);
  return h;
}

template <typename T, std::size_t NMaxTypes>
constexpr hash_data<NMaxTypes> static_type_hash(
    T const*, hash_data<NMaxTypes> h) noexcept {
  using Type = decay_t<T>;

  auto const base_hash = static_type2str_hash<Type>();
  auto const [ordering, inserted] = h.done_.add(base_hash);
  if (!inserted) {
    return h.combine(ordering);
  }

  if constexpr (is_pointer_v<Type>) {
    using PointeeType = remove_pointer_t<Type>;
    if constexpr (std::is_void_v<PointeeType>) {
      return h.combine(hash("void*"));
    } else {
      h = h.combine(hash("pointer"));
      return static_type_hash(static_cast<remove_pointer_t<Type>*>(nullptr), h);
    }
  } else if constexpr (std::is_integral_v<Type>) {
    return h.combine(hash("i")).combine(sizeof(Type));
  } else if constexpr (std::is_scalar_v<Type>) {
    return h.combine(base_hash);
  } else {
    static_assert(to_tuple_works_v<Type>, "Please implement custom type hash.");
    return hash_type_list(detail::hashed_members_t<Type>{},
                          h.combine(hash("struct")));
  }
}

template <std::size_t Bits, std::size_t Size, std::size_t NMaxTypes>
constexpr auto static_type_hash(detail::bit_field_shape<Bits, Size> const*,
                                hash_data<NMaxTypes> const h) noexcept {
  return h.combine(hash("bitfield")).combine(Bits).combine(Size);
}

template <std::size_t Offset, std::size_t Size, std::size_t Alignment,
          std::size_t NMaxTypes>
constexpr auto static_type_hash(
    detail::skipped_shape<Offset, Size, Alignment> const*,
    hash_data<NMaxTypes> const h) noexcept {
  return h.combine(hash("skipped"))
      .combine(Offset)
      .combine(Size)
      .combine(Alignment);
}

template <typename Rep, typename Period, std::size_t NMaxTypes>
constexpr auto static_type_hash(std::chrono::duration<Rep, Period> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("duration"));
  h = static_type_hash(null<Rep>(), h);
  h = static_type_hash(null<Period>(), h);
  return h;
}

template <typename A, typename B, std::size_t NMaxTypes>
constexpr auto static_type_hash(std::pair<A, B> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("pair"));
  h = static_type_hash(null<A>(), h);
  h = static_type_hash(null<B>(), h);
  return h;
}

template <typename Clock, typename Duration, std::size_t NMaxTypes>
constexpr auto static_type_hash(std::chrono::time_point<Clock, Duration> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("timepoint"));
  h = static_type_hash(null<Duration>(), h);
  h = static_type_hash(null<Clock>(), h);
  return h;
}

template <typename T, std::size_t Size, std::size_t NMaxTypes>
constexpr auto static_type_hash(array<T, Size> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = static_type_hash(null<T>(), h);
  return h.combine(hash("array")).combine(Size);
}

template <typename T, template <typename> typename Ptr, bool Indexed,
          typename TemplateSizeType, std::size_t NMaxTypes>
constexpr auto static_type_hash(
    basic_vector<T, Ptr, Indexed, TemplateSizeType> const*,
    hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("vector"));
  return static_type_hash(null<T>(), h);
}

template <typename T, typename Ptr, std::size_t NMaxTypes>
constexpr auto static_type_hash(basic_unique_ptr<T, Ptr> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("unique_ptr"));
  return static_type_hash(null<T>(), h);
}

template <typename T, template <typename> typename Ptr, typename GetKey,
          typename GetValue, typename Hash, typename Eq, std::size_t NMaxTypes>
constexpr auto static_type_hash(
    hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq> const*,
    hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("hash_storage"));
  return static_type_hash(null<T>(), h);
}

template <std::size_t NMaxTypes, typename... T>
constexpr auto static_type_hash(variant<T...> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("variant"));
  ((h = static_type_hash(null<T>(), h)), ...);
  return h;
}

template <std::size_t NMaxTypes, typename... T>
constexpr auto static_type_hash(tuple<T...> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("tuple"));
  ((h = static_type_hash(null<T>(), h)), ...);
  return h;
}

template <typename Ptr, std::size_t NMaxTypes>
constexpr auto static_type_hash(generic_string<Ptr> const*,
                                hash_data<NMaxTypes> h) noexcept {
  return h.combine(hash("string"));
}

template <typename Ptr, std::size_t NMaxTypes>
constexpr auto static_type_hash(basic_string<Ptr> const*,
                                hash_data<NMaxTypes> h) noexcept {
  return h.combine(hash("string"));
}

template <typename Ptr, std::size_t NMaxTypes>
constexpr auto static_type_hash(basic_string_view<Ptr> const*,
                                hash_data<NMaxTypes> h) noexcept {
  return h.combine(hash("string"));
}

template <typename Ptr, std::size_t NMaxTypes>
constexpr auto static_type_hash(generic_cstring<Ptr> const*,
                                hash_data<NMaxTypes> h) noexcept {
  return h.combine(hash("cstring"));
}

template <typename Ptr, std::size_t NMaxTypes>
constexpr auto static_type_hash(basic_cstring<Ptr> const*,
                                hash_data<NMaxTypes> h) noexcept {
  return h.combine(hash("cstring"));
}

template <typename T, std::size_t NMaxTypes>
constexpr auto static_type_hash(indexed<T> const*,
                                hash_data<NMaxTypes> h) noexcept {
  return static_type_hash(null<T>(), h);
}

template <typename T, typename Tag, std::size_t NMaxTypes>
constexpr auto static_type_hash(strong<T, Tag> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = static_type_hash(null<T>(), h);
  return h;
}

template <typename T, std::size_t NMaxTypes>
constexpr auto static_type_hash(optional<T> const*,
                                hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("optional"));
  h = static_type_hash(null<T>(), h);
  return h;
}

template <typename T, typename SizeType, template <typename> typename Vec,
          std::size_t Log2MaxEntriesPerBucket, std::size_t NMaxTypes>
constexpr auto static_type_hash(
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket> const*,
    hash_data<NMaxTypes> h) noexcept {
  h = h.combine(hash("dynamic_fws_multimap"));
  h = static_type_hash(null<Vec<SizeType>>(), h);
  h = static_type_hash(null<Vec<T>>(), h);
  h = h.combine(Log2MaxEntriesPerBucket);
  return h;
}

template <typename DataType,  //
          template <typename, typename...> typename VectorType,  //
          std::uint32_t Dims,  //
          typename NumType,  //
          std::uint32_t MaxItems,  //
          typename SizeType,  //
          std::size_t NMaxTypes>
constexpr auto static_type_hash(
    basic_rtree<DataType, VectorType, Dims, NumType, MaxItems, SizeType> const*,
    hash_data<NMaxTypes> h) noexcept {
  using rtree_t =
      basic_rtree<DataType, VectorType, Dims, NumType, MaxItems, SizeType>;
  h = h.combine(hash("rtree"));
  h = h.combine(MaxItems);
  h = static_type_hash(null<typename rtree_t::node_idx_t>(), h);
  h = static_type_hash(null<DataType>(), h);
  h = static_type_hash(null<unsigned>(), h);
  h = static_type_hash(null<typename rtree_t::rect>(), h);
  return h;
}

template <typename T, std::size_t NMaxTypes = 256U>
constexpr hash_t static_type_hash() noexcept {
  auto const h = static_type_hash(null<T>(), hash_data<NMaxTypes>{}).h_;
  return sizeof(offset_t) == 8U ? h : hash_combine(h, sizeof(offset_t));
}

}  // namespace cista
