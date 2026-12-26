#pragma once

#include <chrono>
#include <cstdint>
#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <vector>

#include "cista/aligned_alloc.h"
#include "cista/attributes.h"
#include "cista/cista_member_offset.h"
#include "cista/containers.h"
#include "cista/decay.h"
#include "cista/endian/conversion.h"
#include "cista/engine/byte_range.h"
#include "cista/engine/container_model.h"
#include "cista/engine/load_analysis.h"
#include "cista/engine/save_analysis.h"
#include "cista/exception.h"
#include "cista/free_self_allocated.h"
#include "cista/hash.h"
#include "cista/mode.h"
#include "cista/offset_t.h"
#include "cista/reflection/backend.h"
#include "cista/reflection/for_each_field.h"
#include "cista/reflection/schema.h"
#include "cista/serialized_size.h"
#include "cista/strong.h"
#include "cista/targets/buf.h"
#include "cista/targets/file.h"
#include "cista/type_hash/static_type_hash.h"
#include "cista/type_hash/type_hash.h"
#include "cista/unused_param.h"
#include "cista/verify.h"

namespace cista {

// =============================================================================
// SERIALIZE
// -----------------------------------------------------------------------------
struct pending_offset {
  void const* origin_ptr_;
  offset_t pos_;
};

struct vector_range {
  bool contains(void const* begin, void const* ptr) const noexcept {
    auto const ptr_int = reinterpret_cast<uintptr_t>(ptr);
    auto const from = reinterpret_cast<uintptr_t>(begin);
    auto const to =
        reinterpret_cast<uintptr_t>(begin) + static_cast<uintptr_t>(size_);
    return ptr_int >= from && ptr_int < to;
  }

  offset_t offset_of(void const* begin, void const* ptr) const noexcept {
    return start_ + static_cast<offset_t>(reinterpret_cast<uintptr_t>(ptr) -
                                          reinterpret_cast<uintptr_t>(begin));
  }

  offset_t start_;
  std::size_t size_;
};

namespace detail {

// Bytes that belong to other members although they lie inside the object that
// is being serialized: a derived class may put its members into the tail
// padding of a base class. write_zeros leaves them alone. The nodes form a
// stack (nested objects), see protect_shared_bytes.
struct protected_bytes {
  bool contains(offset_t const x) const noexcept {
    for (auto const* p = this; p != nullptr; p = p->next_) {
      for (auto i = std::size_t{0U}; i != p->n_ranges_; ++i) {
        auto const from =
            p->pos_ + static_cast<offset_t>(p->ranges_[i].offset_);
        if (x >= from &&
            x < from + static_cast<offset_t>(p->ranges_[i].size_)) {
          return true;
        }
      }
    }
    return false;
  }

  byte_range const* ranges_;  // relative to pos_
  std::size_t n_ranges_;
  offset_t pos_;
  protected_bytes const* next_;
};

}  // namespace detail

// TrackPointers: record where objects were written, so that non-owning
// pointers (raw pointers, offset_ptr) can be resolved. The top-level
// serialize() turns it off when the reflection engine proves that no such
// pointer is reachable from the root type.
template <typename Target, mode Mode, bool TrackPointers = true>
struct serialization_context {
  static constexpr auto const MODE = Mode;
  static constexpr auto const TRACK_POINTERS = TrackPointers;

  explicit serialization_context(Target& t) : t_{t} {}

  offset_t write(void const* ptr, std::size_t const size,
                 std::size_t const alignment = 0) {
    return t_.write(ptr, size, alignment);
  }

  template <typename T>
  void write(offset_t const pos, T const& val) {
    t_.write(static_cast<std::size_t>(pos), val);
  }

  template <typename T>
  bool resolve_pointer(offset_ptr<T> const& ptr, offset_t const pos,
                       bool const add_pending = true) {
    return resolve_pointer(ptr.get(), pos, add_pending);
  }

  template <typename Ptr>
  bool resolve_pointer(Ptr ptr, offset_t const pos,
                       bool const add_pending = true) {
    if (std::is_same_v<decay_t<remove_pointer_t<Ptr>>, void> && add_pending) {
      write(pos, convert_endian<MODE>(NULLPTR_OFFSET));
      return true;
    }
    if (ptr == nullptr) {
      write(pos, convert_endian<MODE>(NULLPTR_OFFSET));
      return true;
    }
    if (auto const it = offsets_.find(ptr_cast(ptr)); it != end(offsets_)) {
      write(pos, convert_endian<MODE>(it->second - pos));
      return true;
    }
    if (auto const offset = resolve_vector_range_ptr(ptr); offset.has_value()) {
      write(pos, convert_endian<MODE>(*offset - pos));
      return true;
    }
    if (add_pending) {
      write(pos, convert_endian<MODE>(NULLPTR_OFFSET));
      pending_.emplace_back(pending_offset{ptr_cast(ptr), pos});
      return true;
    }
    return false;
  }

  template <typename Ptr>
  std::optional<offset_t> resolve_vector_range_ptr(Ptr ptr) {
    if (vector_ranges_.empty()) {
      return std::nullopt;
    }
    auto const vec_it = vector_ranges_.upper_bound(ptr);
    if (vec_it == begin(vector_ranges_)) {
      return std::nullopt;
    }
    auto const pred = std::prev(vec_it);
    return pred->second.contains(pred->first, ptr)
               ? std::make_optional(pred->second.offset_of(pred->first, ptr))
               : std::nullopt;
  }

  std::uint64_t checksum(offset_t const from) const noexcept {
    return t_.checksum(from);
  }

  cista::raw::hash_map<void const*, offset_t> offsets_;
  std::map<void const*, vector_range> vector_ranges_;
  std::vector<pending_offset> pending_;
  detail::protected_bytes const* protected_{nullptr};
  Target& t_;
};

namespace detail {

// Protects the ranges while the object that contains them is serialized.
template <typename Ctx>
struct protect_shared_bytes {
  protect_shared_bytes(Ctx& c, byte_range const* ranges, std::size_t const n,
                       offset_t const pos)
      : c_{c}, node_{ranges, n, pos, c.protected_} {
    if (n != 0U) {
      c_.protected_ = &node_;
    }
  }
  ~protect_shared_bytes() { c_.protected_ = node_.next_; }
  protect_shared_bytes(protect_shared_bytes const&) = delete;
  protect_shared_bytes& operator=(protect_shared_bytes const&) = delete;

  Ctx& c_;
  protected_bytes node_;
};

// mode::ZERO_PADDING: bytes that carry no data are written as 0.
template <typename Ctx>
void write_zeros(Ctx& c, offset_t pos, std::size_t n) {
  if (c.protected_ != nullptr) {
    for (; n != 0U; --n, ++pos) {
      if (!c.protected_->contains(pos)) {
        c.write(pos, std::uint8_t{0U});
      }
    }
    return;
  }
  for (; n >= sizeof(std::uint64_t); n -= sizeof(std::uint64_t)) {
    c.write(pos, std::uint64_t{0U});
    pos += static_cast<offset_t>(sizeof(std::uint64_t));
  }
  for (; n != 0U; --n) {
    c.write(pos, std::uint8_t{0U});
    ++pos;
  }
}

// Zeros every byte of [pos, pos + size) that lies in none of the ranges.
template <typename Ctx, std::size_t N>
void zero_gaps(Ctx& c, offset_t const pos, std::size_t const size,
               std::array<byte_range, N> ranges) {
  std::sort(begin(ranges), end(ranges),
            [](byte_range const& a, byte_range const& b) {
              return a.offset_ < b.offset_;
            });
  auto cur = std::size_t{0U};
  for (auto const& r : ranges) {
    if (r.offset_ > cur) {
      write_zeros(c, pos + static_cast<offset_t>(cur), r.offset_ - cur);
    }
    cur = std::max(cur, r.offset_ + r.size_);
  }
  if (cur < size) {
    write_zeros(c, pos + static_cast<offset_t>(cur), size - cur);
  }
}

// Writes n integers (or characters) with converted endianness, several per
// write to the target.
template <typename Ctx, typename T>
void write_converted(Ctx& c, offset_t pos, T const* el, std::size_t n) {
  constexpr auto const block_size = std::size_t{64U};
  auto block = std::array<T, block_size>{};
  for (; n >= block_size; n -= block_size, el += block_size) {
    for (auto i = std::size_t{0U}; i != block_size; ++i) {
      block[i] = convert_endian<Ctx::MODE>(el[i]);
    }
    c.write(pos, block);
    pos += static_cast<offset_t>(sizeof(block));
  }
  for (; n != 0U; --n, ++el) {
    c.write(pos, convert_endian<Ctx::MODE>(*el));
    pos += static_cast<offset_t>(sizeof(T));
  }
}

// Run-time version of shared_bytes_of, for types that are read without
// reflection and for cista_members() types: the bytes inside `member` that
// belong to other members of *origin (a base class in the list that
// cista_members() returns, [[no_unique_address]] members).
template <typename T, typename Member>
std::vector<byte_range> find_shared_bytes(T const* origin,
                                          Member const* member) {
  auto r = std::vector<byte_range>{};
  auto const from = static_cast<std::size_t>(offset_between(origin, member));
  auto const to = from + sizeof(Member);
  for_each_ptr_field(*origin, [&](auto& other) {
    using Other =
        std::remove_cv_t<std::remove_pointer_t<decay_t<decltype(other)>>>;
    if constexpr (!std::is_empty_v<Other>) {
      auto const o_from =
          static_cast<std::size_t>(offset_between(origin, other));
      auto const o_to = o_from + sizeof(Other);
      if ((o_from > from ||
           (std::is_empty_v<Member> && o_from + sizeof(Other) > from)) &&
          o_from < to) {
        auto const start = std::max(from, o_from);
        r.push_back(byte_range{start, std::min(to, o_to) - start});
      }
    }
  });
  return r;
}

// Serializes the member at `el`, but leaves the bytes in `shared` alone (they
// are relative to the object at parent_pos and belong to other members).
template <typename Ctx, typename Member, typename Ranges>
void serialize_protected(Ctx& c, Member const* el, offset_t const pos,
                         Ranges const& shared, offset_t const parent_pos) {
  auto const guard =
      protect_shared_bytes<Ctx>{c, shared.data(), shared.size(), parent_pos};
  serialize(c, el, pos);
}

#if CISTA_HAS_REFLECTION

// What no function that reads the members of a T can work with.
template <typename Ctx, typename T>
consteval void check_members() {
  constexpr auto const reference_error =
      std::string_view{type_scan_v<T>.reference_error_};
  static_assert(reference_error.empty(), reference_error);
  // Bit-fields are copied with the bytes of their object; their bit order
  // depends on the ABI, so they cannot be converted.
  static_assert(
      bit_fields_v<T>.size() == 0U || !endian_conversion_necessary<Ctx::MODE>(),
      "cista: bit-fields cannot be serialized with "
      "SERIALIZE_BIG_ENDIAN on this platform");
}

// Zeros what the block copy of *origin has written although it is no data:
// the padding (ZERO_PADDING) and the members marked [[=cista::attr::skip]].
template <typename Ctx, typename T>
void clear_unserialized(Ctx& c, T const* origin, offset_t const pos) {
  if constexpr (zero_padding_v<Ctx>) {
    template for (constexpr auto r : direct_padding_v<T>) {
      write_zeros(c, pos + static_cast<offset_t>(r.offset_), r.size_);
    }
  }
  // Skipped members, except for the bytes that they share with others.
  template for (constexpr auto m : skipped_fields_v<T>) {
    if constexpr (!std::meta::is_bit_field(m)) {
      constexpr auto const& shared = shared_bytes_v<T, m>;
      auto const guard =
          protect_shared_bytes<Ctx>{c, shared.data(), shared.size(), pos};
      write_zeros(c, pos + static_cast<offset_t>(std::meta::offset_of(m).bytes),
                  sizeof(field_type_t<m>));
    }
  }
  // Bit-fields: only the bits of skipped bit-fields are cleared, and with
  // ZERO_PADDING the bits that belong to none.
  template for (constexpr auto b : bit_field_bytes_v<T>) {
    if constexpr (b.skipped_ ||
                  (zero_padding_v<Ctx> && b.keep_mask_ != 0xFFU)) {
      auto const byte =
          reinterpret_cast<std::uint8_t const*>(origin)[b.offset_];
      c.write(pos + static_cast<offset_t>(b.offset_),
              static_cast<std::uint8_t>(byte & b.keep_mask_));
    }
  }
}

// Direct member loop: verbatim members are skipped at compile time, the
// offsets of the others are constants.
template <typename Ctx, typename T>
void serialize_members(Ctx& c, T const* origin, offset_t const pos) {
  template for (constexpr auto m : fields_v<T>) {
    using Member = std::remove_cv_t<field_type_t<m>>;
    if constexpr (!ser_verbatim_v<Ctx, Member>) {
      constexpr auto const off =
          static_cast<offset_t>(std::meta::offset_of(m).bytes);
      if constexpr (needs_protection<Ctx, T, Member>()) {
        serialize_protected(c, &(origin->[:m:]), pos + off,
                            shared_bytes_v<T, m>, pos);
      } else {
        serialize(c, &(origin->[:m:]), pos + off);
      }
    }
  }
}

#endif

// Without reflection, and for cista_members() types: the offsets, the shared
// bytes and the padding are found at run time.
template <typename Ctx, typename T>
void serialize_members_at_run_time(Ctx& c, T const* origin,
                                   offset_t const pos) {
  // Not for cista_members() types: they may leave members out on purpose.
  constexpr auto const zero_gaps =
      zero_padding_v<Ctx> && !has_cista_members_v<T>;
  auto covered = std::size_t{0U};
  CISTA_UNUSED_PARAM(covered)
  for_each_ptr_field(*origin, [&](auto& member) {
    using Member = decay_t<std::remove_pointer_t<decay_t<decltype(member)>>>;
    auto const member_offset = offset_between(origin, member);
    if constexpr (zero_gaps) {
      auto const off = static_cast<std::size_t>(member_offset);
      if (off > covered) {
        write_zeros(c, pos + static_cast<offset_t>(covered), off - covered);
      }
      covered = std::max(covered, off + sizeof(*member));
    }
    if constexpr (!ser_verbatim_v<Ctx, Member>) {
      if constexpr (may_write_zeros<Ctx, Member>()) {
        serialize_protected(c, member, pos + member_offset,
                            find_shared_bytes(origin, member), pos);
      } else {
        serialize(c, member, pos + member_offset);
      }
    }
  });
  if constexpr (zero_gaps) {
    if (covered < sizeof(T)) {
      write_zeros(c, pos + static_cast<offset_t>(covered), sizeof(T) - covered);
    }
  }
}

// Serializes the elements of an array that has been copied to pos.
template <typename Ctx, typename T>
void serialize_elements(Ctx& c, T const* el, std::size_t const size,
                        offset_t const pos) {
  if constexpr (!ser_verbatim_v<Ctx, T>) {
    for (auto i = std::size_t{0U}; i != size; ++i) {
      serialize(c, el + i,
                pos + static_cast<offset_t>(i * serialized_size<T>()));
    }
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
    CISTA_UNUSED_PARAM(size)
    CISTA_UNUSED_PARAM(pos)
  }
}

}  // namespace detail

template <typename Ctx, typename T>
detail::generic_tag serialize(Ctx& c, T const* origin, offset_t const pos) {
  using Type = decay_t<T>;
  if constexpr (std::is_union_v<Type>) {
    static_assert(std::is_standard_layout_v<Type> &&
                  std::is_trivially_copyable_v<Type>);
  } else if constexpr (is_pointer_v<Type>) {
    c.resolve_pointer(*origin, pos);
  } else if constexpr (is_indexed_v<Type>) {
    using Value = typename Type::value_type;
    if constexpr (Ctx::TRACK_POINTERS) {
      c.offsets_.emplace(origin, pos);
    }
    if constexpr (!detail::ser_verbatim_v<Ctx, Value>) {
      serialize(c, static_cast<Value const*>(origin), pos);
    }
  } else if constexpr (std::is_array_v<Type>) {
    // C-array member (superset types).
    detail::serialize_elements(c, &(*origin)[0], std::extent_v<Type>, pos);
  } else if constexpr (!std::is_scalar_v<Type>) {
    static_assert(to_tuple_works_v<Type>, "Please implement custom serializer");
    static_assert(detail::portable_v<Type>,
                  "CISTA_PORTABLE: the C++17 backend cannot read this type "
                  "(more than 128 members, a base class, a C-array member or "
                  "[[=cista::attr::reflect]])");
#if CISTA_HAS_REFLECTION
    if constexpr (detail::is_reflected_aggregate_v<Type>) {
      detail::check_members<Ctx, Type>();
      detail::clear_unserialized(c, origin, pos);
      detail::serialize_members(c, origin, pos);
    } else
#endif
    {
      detail::serialize_members_at_run_time(c, origin, pos);
    }
  } else if constexpr (std::numeric_limits<Type>::is_integer) {
    c.write(pos, convert_endian<Ctx::MODE>(*origin));
  } else {
    CISTA_UNUSED_PARAM(origin)
    CISTA_UNUSED_PARAM(pos)
  }
  return {};
}

namespace detail {

// The memory layout of basic_vector and of a generic_string on the heap, with
// the pointer already replaced by its offset.
template <typename SizeType>
struct vector_header {
  offset_t el_;
  SizeType used_size_, allocated_size_;
  bool self_allocated_;
  std::uint8_t fill_0_;
  std::uint16_t fill_1_;
  std::uint32_t fill_2_;
};

struct string_header {
  bool is_short_, self_allocated_;
  std::uint16_t fill_;
  std::uint32_t size_;
  offset_t ptr_;
};

}  // namespace detail

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType>
detail::cista_overload serialize(
    Ctx& c, basic_vector<T, Ptr, Indexed, TemplateSizeType> const* origin,
    offset_t const pos) {
  using Type = basic_vector<T, Ptr, Indexed, TemplateSizeType>;

  auto const size = serialized_size<T>() * origin->used_size_;
  auto const start = origin->empty()
                         ? NULLPTR_OFFSET
                         : c.write(static_cast<T const*>(origin->el_), size,
                                   std::alignment_of_v<T>);

  auto const el_offset = convert_endian<Ctx::MODE>(
      start == NULLPTR_OFFSET ? start
                              : start - cista_member_offset(Type, el_) - pos);
  auto const used_size = convert_endian<Ctx::MODE>(origin->used_size_);
  using Header = detail::vector_header<typename Type::size_type>;
  if constexpr (sizeof(Header) == sizeof(Type) &&
                sizeof(origin->el_) == sizeof(offset_t)) {
    // One write instead of four.
    c.write(pos,
            Header{el_offset, used_size, used_size, false, origin->__fill_0__,
                   origin->__fill_1__, origin->__fill_2__});
  } else {
    c.write(pos + cista_member_offset(Type, el_), el_offset);
    c.write(pos + cista_member_offset(Type, allocated_size_), used_size);
    c.write(pos + cista_member_offset(Type, used_size_), used_size);
    c.write(pos + cista_member_offset(Type, self_allocated_), false);
  }

  if constexpr (Indexed && Ctx::TRACK_POINTERS) {
    if (origin->el_ != nullptr) {
      c.vector_ranges_.emplace(origin->el_, vector_range{start, size});
    }
  }

  // Elements that are verbatim (for example integers that need no endian
  // conversion) were already copied in their complete serialized
  // representation by c.write above.
  if constexpr (!detail::is_verbatim_integer_vector<Type, Ctx::MODE>::value &&
                !detail::ser_verbatim_v<Ctx, T>) {
    if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
      if (origin->el_ != nullptr) {
        detail::write_converted(c, start, static_cast<T const*>(origin->el_),
                                origin->used_size_);
      }
    } else if (origin->el_ != nullptr) {
      detail::serialize_elements(c, static_cast<T const*>(origin->el_),
                                 origin->used_size_, start);
    }
  }
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload serialize(Ctx& c, generic_string<Ptr> const* origin,
                                 offset_t const pos) {
  using Type = generic_string<Ptr>;
  using CharT = typename Type::CharT;

  if (origin->is_short()) {
    if constexpr (sizeof(CharT) > 1U) {
      for (auto i = std::size_t{0U}; i != Type::short_length_limit; ++i) {
        c.write(pos + cista_member_offset(Type, s_.s_) +
                    static_cast<offset_t>(i * sizeof(CharT)),
                convert_endian<Ctx::MODE>(origin->s_.s_[i]));
      }
    }
    return detail::cista_overload();
  }

  auto const start =
      (origin->h_.ptr_ == nullptr)
          ? NULLPTR_OFFSET
          // Aligned for the character type: before, wide characters could
          // land on an odd offset and the buffer failed the alignment check
          // on load. (No change for char: alignment 1.)
          : c.write(origin->data(), origin->size() * sizeof(CharT),
                    std::alignment_of_v<CharT>);
  if constexpr (sizeof(CharT) > 1U &&
                endian_conversion_necessary<Ctx::MODE>()) {
    if (start != NULLPTR_OFFSET) {
      detail::write_converted(c, start, origin->data(), origin->size());
    }
  }
  auto const ptr_offset = convert_endian<Ctx::MODE>(
      start == NULLPTR_OFFSET
          ? start
          : start - cista_member_offset(Type, h_.ptr_) - pos);
  auto const size = convert_endian<Ctx::MODE>(origin->h_.size_);
  if constexpr (sizeof(detail::string_header) == sizeof(Type) &&
                sizeof(origin->h_.ptr_) == sizeof(offset_t)) {
    // One write instead of three.
    c.write(pos, detail::string_header{false, false, origin->h_.__fill__, size,
                                       ptr_offset});
  } else {
    c.write(pos + cista_member_offset(Type, h_.ptr_), ptr_offset);
    c.write(pos + cista_member_offset(Type, h_.size_), size);
    c.write(pos + cista_member_offset(Type, h_.self_allocated_), false);
  }
  return detail::cista_overload();
}

template <typename Ctx, typename T, typename SizeType,
          template <typename> typename Vec, std::size_t Log2MaxEntriesPerBucket>
detail::cista_overload serialize(
    Ctx& c,
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket> const*
        origin,
    offset_t const pos) {
  using Type =
      dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>;
  serialize(c, &origin->index_, pos + cista_member_offset(Type, index_));
  serialize(c, &origin->data_, pos + cista_member_offset(Type, data_));
  serialize(c, &origin->free_buckets_,
            pos + cista_member_offset(Type, free_buckets_));
  serialize(c, &origin->element_count_,
            pos + cista_member_offset(Type, element_count_));
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload serialize(Ctx& c, generic_cstring<Ptr> const* origin,
                                 offset_t const pos) {
  using Type = generic_cstring<Ptr>;

  if (origin->is_short()) {
    return detail::cista_overload();
  }

  const auto* data = origin->data();
  auto size = origin->size();
  std::string buf;
  if (!origin->is_owning()) {
    buf = origin->str();
    data = buf.data();
    size = static_cast<decltype(size)>(buf.size());
  }
  auto capacity = size + 1;

  auto const start = c.write(data, capacity);
  c.write(pos + cista_member_offset(Type, h_.ptr_),
          convert_endian<Ctx::MODE>(start - cista_member_offset(Type, h_.ptr_) -
                                    pos));
  c.write(pos + cista_member_offset(Type, h_.size_),
          convert_endian<Ctx::MODE>(origin->h_.size_));
  c.write(pos + cista_member_offset(Type, h_.self_allocated_), false);
  c.write(pos + cista_member_offset(Type, h_.minus_one_),
          static_cast<char>(-1));
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload serialize(Ctx& c, basic_string<Ptr> const* origin,
                                 offset_t const pos) {
  serialize(c, static_cast<generic_string<Ptr> const*>(origin), pos);
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload serialize(Ctx& c, basic_string_view<Ptr> const* origin,
                                 offset_t const pos) {
  serialize(c, static_cast<generic_string<Ptr> const*>(origin), pos);
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload serialize(Ctx& c, basic_cstring<Ptr> const* origin,
                                 offset_t const pos) {
  serialize(c, static_cast<generic_cstring<Ptr> const*>(origin), pos);
  return detail::cista_overload();
}

template <typename Ctx, typename T, typename Ptr>
detail::cista_overload serialize(Ctx& c, basic_unique_ptr<T, Ptr> const* origin,
                                 offset_t const pos) {
  using Type = basic_unique_ptr<T, Ptr>;

  auto const start =
      origin->el_ == nullptr
          ? NULLPTR_OFFSET
          : c.write(origin->el_, serialized_size<T>(), std::alignment_of_v<T>);

  c.write(pos + cista_member_offset(Type, el_),
          convert_endian<Ctx::MODE>(
              start == NULLPTR_OFFSET
                  ? start
                  : start - cista_member_offset(Type, el_) - pos));
  c.write(pos + cista_member_offset(Type, self_allocated_), false);

  if (origin->el_ != nullptr) {
    if constexpr (Ctx::TRACK_POINTERS) {
      c.offsets_[origin->el_] = start;
    }
    if constexpr (!detail::ser_verbatim_v<Ctx, T>) {
      serialize(c, ptr_cast(origin->el_), start);
    }
  }
  return detail::cista_overload();
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
detail::cista_overload serialize(
    Ctx& c, hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq> const* origin,
    offset_t const pos) {
  using Type = hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>;

  auto const start =
      origin->entries_ == nullptr
          ? NULLPTR_OFFSET
          : c.write(origin->entries_,
                    static_cast<std::size_t>(
                        origin->capacity_ * serialized_size<T>() +
                        (origin->capacity_ + 1 + Type::WIDTH) *
                            sizeof(typename Type::ctrl_t)),
                    std::alignment_of_v<T>);
  auto const ctrl_start =
      start == NULLPTR_OFFSET
          ? c.write(Type::empty_group(), 16U * sizeof(typename Type::ctrl_t),
                    std::alignment_of_v<typename Type::ctrl_t>)
          : start +
                static_cast<offset_t>(origin->capacity_ * serialized_size<T>());

  c.write(pos + cista_member_offset(Type, entries_),
          convert_endian<Ctx::MODE>(
              start == NULLPTR_OFFSET
                  ? start
                  : start - cista_member_offset(Type, entries_) - pos));
  c.write(pos + cista_member_offset(Type, ctrl_),
          convert_endian<Ctx::MODE>(
              ctrl_start == NULLPTR_OFFSET
                  ? ctrl_start
                  : ctrl_start - cista_member_offset(Type, ctrl_) - pos));

  c.write(pos + cista_member_offset(Type, self_allocated_), false);

  c.write(pos + cista_member_offset(Type, size_),
          convert_endian<Ctx::MODE>(origin->size_));
  c.write(pos + cista_member_offset(Type, capacity_),
          convert_endian<Ctx::MODE>(origin->capacity_));
  c.write(pos + cista_member_offset(Type, growth_left_),
          convert_endian<Ctx::MODE>(origin->growth_left_));

  if constexpr (detail::zero_padding_v<Ctx>) {
    // The bytes after self_allocated_, and the unused slots.
    constexpr auto const range = [](offset_t const off,
                                    std::size_t const size) {
      return detail::byte_range{static_cast<std::size_t>(off), size};
    };
    detail::zero_gaps(
        c, pos, sizeof(Type),
        std::array{
            range(cista_member_offset(Type, entries_),
                  sizeof(origin->entries_)),
            range(cista_member_offset(Type, ctrl_), sizeof(origin->ctrl_)),
            range(cista_member_offset(Type, size_), sizeof(origin->size_)),
            range(cista_member_offset(Type, capacity_),
                  sizeof(origin->capacity_)),
            range(cista_member_offset(Type, growth_left_),
                  sizeof(origin->growth_left_)),
            range(cista_member_offset(Type, self_allocated_), 1U)});
    if (origin->entries_ != nullptr) {
      for (auto i = 0U; i != origin->capacity_; ++i) {
        if (!Type::is_full(origin->ctrl_[i])) {
          detail::write_zeros(
              c, start + static_cast<offset_t>(i * serialized_size<T>()),
              serialized_size<T>());
        }
      }
    }
  }

  if constexpr (detail::ser_verbatim_v<Ctx, T> &&
                !detail::zero_padding_v<Ctx>) {
    // The entries were copied in their complete representation above.
  } else if (origin->entries_ != nullptr) {
    auto i = 0u;
    for (auto it = start;
         it != start + static_cast<offset_t>(origin->capacity_ *
                                             serialized_size<T>());
         it += serialized_size<T>(), ++i) {
      if (Type::is_full(origin->ctrl_[i])) {
        serialize(c, static_cast<T*>(origin->entries_ + i), it);
      }
    }
  }
  return detail::cista_overload();
}

template <typename Ctx, typename Rep, typename Period>
detail::cista_overload serialize(
    Ctx& c, std::chrono::duration<Rep, Period> const* origin,
    offset_t const pos) {
  static_assert(sizeof(origin->count()) == sizeof(*origin));
  c.write(pos, convert_endian<Ctx::MODE>(origin->count()));
  return detail::cista_overload();
}

template <typename Ctx, typename Clock, typename Dur>
detail::cista_overload serialize(
    Ctx& c, std::chrono::time_point<Clock, Dur> const* origin,
    offset_t const pos) {
  static_assert(sizeof(origin->time_since_epoch().count()) == sizeof(*origin));
  c.write(pos, convert_endian<Ctx::MODE>(origin->time_since_epoch().count()));
  return detail::cista_overload();
}

template <typename Ctx, std::size_t Size>
detail::cista_overload serialize(Ctx& c, bitset<Size> const* origin,
                                 offset_t const pos) {
  serialize(c, &origin->blocks_, pos);
  return detail::cista_overload();
}

template <typename Ctx, typename T, std::size_t Size>
detail::cista_overload serialize(Ctx& c, array<T, Size> const* origin,
                                 offset_t const pos) {
  detail::serialize_elements(c, origin->data(), Size, pos);
  return detail::cista_overload();
}

template <typename Ctx, typename A, typename B>
detail::cista_overload serialize(Ctx& c, pair<A, B> const* origin,
                                 offset_t const pos) {
  using Type = decay_t<decltype(*origin)>;
  if constexpr (detail::zero_padding_v<Ctx>) {
    detail::zero_gaps(
        c, pos, sizeof(Type),
        std::array{detail::byte_range{static_cast<std::size_t>(
                                          cista_member_offset(Type, first)),
                                      sizeof(A)},
                   detail::byte_range{static_cast<std::size_t>(
                                          cista_member_offset(Type, second)),
                                      sizeof(B)}});
  }
  if constexpr (!detail::ser_verbatim_v<Ctx, A>) {
    serialize(c, &origin->first, pos + cista_member_offset(Type, first));
  }
  if constexpr (!detail::ser_verbatim_v<Ctx, B>) {
    serialize(c, &origin->second, pos + cista_member_offset(Type, second));
  }
  return detail::cista_overload();
}

template <typename Ctx, typename A, typename B>
detail::cista_overload serialize(Ctx& c, std::pair<A, B> const* origin,
                                 offset_t const pos) {
  using Type = decay_t<decltype(*origin)>;
  if constexpr (detail::zero_padding_v<Ctx>) {
    detail::zero_gaps(
        c, pos, sizeof(Type),
        std::array{detail::byte_range{static_cast<std::size_t>(
                                          cista_member_offset(Type, first)),
                                      sizeof(A)},
                   detail::byte_range{static_cast<std::size_t>(
                                          cista_member_offset(Type, second)),
                                      sizeof(B)}});
  }
  if constexpr (!detail::ser_verbatim_v<Ctx, A>) {
    serialize(c, &origin->first, pos + cista_member_offset(Type, first));
  }
  if constexpr (!detail::ser_verbatim_v<Ctx, B>) {
    serialize(c, &origin->second, pos + cista_member_offset(Type, second));
  }
  return detail::cista_overload();
}

template <typename Ctx, typename... T>
detail::cista_overload serialize(Ctx& c, variant<T...> const* origin,
                                 offset_t const pos) {
  using Type = decay_t<decltype(*origin)>;
  c.write(pos + cista_member_offset(Type, idx_),
          convert_endian<Ctx::MODE>(origin->idx_));
  auto const offset = cista_member_offset(Type, storage_);
  if constexpr (detail::zero_padding_v<Ctx>) {
    // Everything but the index and the active alternative.
    auto active = std::size_t{0U};
    if (origin->idx_ != Type::NO_VALUE) {
      origin->apply([&](auto&& t) { active = sizeof(t); });
    }
    detail::zero_gaps(
        c, pos, sizeof(Type),
        std::array{
            detail::byte_range{
                static_cast<std::size_t>(cista_member_offset(Type, idx_)),
                sizeof(origin->idx_)},
            detail::byte_range{static_cast<std::size_t>(offset), active}});
  }
  origin->apply([&](auto&& t) { serialize(c, &t, pos + offset); });
  return detail::cista_overload();
}

template <typename Ctx, typename T>
detail::cista_overload serialize(Ctx& c, optional<T> const* origin,
                                 offset_t const pos) {
  using Type = decay_t<decltype(*origin)>;

  if constexpr (detail::zero_padding_v<Ctx>) {
    detail::zero_gaps(
        c, pos, sizeof(Type),
        std::array{detail::byte_range{static_cast<std::size_t>(
                                          cista_member_offset(Type, valid_)),
                                      1U},
                   detail::byte_range{static_cast<std::size_t>(
                                          cista_member_offset(Type, storage_)),
                                      origin->valid_ ? sizeof(T) : 0U}});
  }
  if (origin->valid_) {
    serialize(c, &origin->value(), pos + cista_member_offset(Type, storage_));
  }
  return detail::cista_overload();
}

template <typename Ctx, typename... T>
detail::cista_overload serialize(Ctx& c, tuple<T...> const* origin,
                                 cista::offset_t const offset) {
  if constexpr (detail::zero_padding_v<Ctx>) {
    ::cista::apply(
        [&](auto&&... args) {
          detail::zero_gaps(
              c, offset, sizeof(tuple<T...>),
              std::array<detail::byte_range, sizeof...(T)>{detail::byte_range{
                  static_cast<std::size_t>(offset_between(origin, &args)),
                  sizeof(args)}...});
        },
        *origin);
  }
  ::cista::apply(
      [&](auto&&... args) {
        (serialize(c, &args, offset + offset_between(origin, &args)), ...);
      },
      *origin);
  return detail::cista_overload();
}

template <typename Ctx, typename T, typename Tag>
detail::cista_overload serialize(Ctx& c, strong<T, Tag> const* origin,
                                 cista::offset_t const offset) {
  serialize(c, &origin->v_, offset);
  return detail::cista_overload();
}

constexpr offset_t integrity_start(mode const m) noexcept {
  offset_t start = 0;
  if (is_mode_enabled(m, mode::WITH_VERSION) ||
      is_mode_enabled(m, mode::WITH_STATIC_VERSION) ||
      is_mode_enabled(m, mode::WITH_SCHEMA_HASH) ||
      is_mode_enabled(m, mode::SKIP_VERSION)) {
    start += sizeof(std::uint64_t);
  }
  return start;
}

constexpr offset_t data_start(mode const m) noexcept {
  auto start = integrity_start(m);
  if (is_mode_enabled(m, mode::WITH_INTEGRITY) ||
      is_mode_enabled(m, mode::SKIP_INTEGRITY)) {
    start += sizeof(std::uint64_t);
  }
  return start;
}

template <mode const Mode = mode::NONE, typename Target, typename T>
void serialize(Target& t, T& value) {
  // The walk asks for overloads with the tracking context: overloads for
  // serialization_context<Target, Mode>& accept no other. A type that has one
  // counts as unknown, which turns tracking on, so it is also called.
  using tracking_context = serialization_context<Target, Mode, true>;
  constexpr auto const track_pointers =
      detail::may_reach_raw_ptr_v<tracking_context, decay_t<T>>;
#if CISTA_HAS_REFLECTION
  // A type without a serializer counts as "may reach a pointer", so the other
  // types need no search for one.
  if constexpr (track_pointers) {
    constexpr auto const error =
        detail::serializer_error_v<tracking_context, decay_t<T>>;
    static_assert(error.empty(), error);
  }
#endif
  auto c = serialization_context<Target, Mode, track_pointers>{t};

  if constexpr (is_mode_enabled(Mode, mode::WITH_VERSION) ||
                is_mode_enabled(Mode, mode::WITH_STATIC_VERSION)) {
    static_assert(is_mode_enabled(Mode, mode::WITH_VERSION) ^
                      is_mode_enabled(Mode, mode::WITH_STATIC_VERSION),
                  "WITH_VERSION cannot be combined with WITH_STATIC_VERSION");

    if constexpr (is_mode_enabled(Mode, mode::WITH_VERSION)) {
      auto const h = convert_endian<Mode>(type_hash<decay_t<T>>());
      c.write(&h, sizeof(h));
    } else {
      constexpr auto const type_hash = static_type_hash<decay_t<T>>();
      auto const h = convert_endian<Mode>(type_hash);
      c.write(&h, sizeof(h));
    }
  }

  if constexpr (is_mode_enabled(Mode, mode::WITH_SCHEMA_HASH)) {
    static_assert(is_mode_disabled(Mode, mode::WITH_VERSION) &&
                      is_mode_disabled(Mode, mode::WITH_STATIC_VERSION),
                  "WITH_SCHEMA_HASH cannot be combined with WITH_VERSION or "
                  "WITH_STATIC_VERSION");
#if CISTA_HAS_REFLECTION
    auto const h = convert_endian<Mode>(schema_hash_v<decay_t<T>>);
    c.write(&h, sizeof(h));
#else
    static_assert(is_mode_disabled(Mode, mode::WITH_SCHEMA_HASH),
                  "WITH_SCHEMA_HASH needs reflection (GCC >= 16, -std=c++26 "
                  "-freflection); buffers written with it can be read "
                  "without reflection with SKIP_VERSION");
#endif
  }

  auto integrity_offset = offset_t{0};
  if constexpr (is_mode_enabled(Mode, mode::WITH_INTEGRITY) ||
                is_mode_enabled(Mode, mode::SKIP_INTEGRITY)) {
    auto const h = hash_t{};
    integrity_offset = c.write(&h, sizeof(h));
  }

  serialize(c, &value,
            c.write(&value, serialized_size<T>(),
                    std::alignment_of_v<decay_t<decltype(value)>>));

  for (auto& p : c.pending_) {
    if (!c.resolve_pointer(p.origin_ptr_, p.pos_, false)) {
      printf("warning: dangling pointer at %" PRI_O " (origin=%p)\n", p.pos_,
             p.origin_ptr_);
    }
  }

  if constexpr (is_mode_enabled(Mode, mode::WITH_INTEGRITY) ||
                is_mode_enabled(Mode, mode::SKIP_INTEGRITY)) {
    auto const csum =
        c.checksum(integrity_offset + static_cast<offset_t>(sizeof(hash_t)));
    c.write(integrity_offset, convert_endian<Mode>(csum));
  }
}

template <mode const Mode = mode::NONE, typename T>
byte_buf serialize(T& el) {
  auto b = buf{};
  serialize<Mode>(b, el);
  return std::move(b.buf_);
}

// =============================================================================
// DESERIALIZE
// -----------------------------------------------------------------------------
namespace detail {

[[noreturn]] CISTA_COLD inline void throw_overflow() {
  throw_exception(std::overflow_error("addition overflow"));
}

}  // namespace detail

template <typename Arg, typename... Args>
Arg checked_addition(Arg a1, Args... aN) {
  using Type = decay_t<Arg>;

  auto add_if_ok = [&](Arg const x) {
    if (x == 0) {
      return;
    }
    if (((x < 0) && (a1 < std::numeric_limits<Type>::min() - x)) ||
        ((x > 0) && (a1 > std::numeric_limits<Type>::max() - x))) {
      detail::throw_overflow();
    }
    a1 = a1 + x;
  };
  (add_if_ok(aN), ...);
  return a1;
}

template <typename Arg, typename... Args>
Arg checked_multiplication(Arg a1, Args... aN) {
  using Type = decay_t<Arg>;
  auto multiply_if_ok = [&](auto x) {
    if (a1 != 0 && ((std::numeric_limits<Type>::max() / a1) < x)) {
      detail::throw_overflow();
    }
    a1 = a1 * x;
  };
  (multiply_if_ok(aN), ...);
  return a1;
}

template <mode Mode>
struct deserialization_context {
  static constexpr auto const MODE = Mode;

  deserialization_context(std::uint8_t const* from, std::uint8_t const* to)
      : from_{reinterpret_cast<intptr_t>(from)},
        to_{reinterpret_cast<intptr_t>(to)} {}

  template <typename T>
  void convert_endian(T& el) const {
    if constexpr (endian_conversion_necessary<MODE>()) {
      el = ::cista::convert_endian<MODE>(el);
    }
  }

  template <typename Ptr>
  void deserialize_ptr(Ptr** ptr) const {
    static_assert(sizeof(Ptr*) == sizeof(offset_t),
                  "raw pointers stay 32bit, so cista::raw doesn't work with "
                  "CISTA_64BIT_OFFSET on 32bit platforms: use cista::offset");
    auto const offset =
        reinterpret_cast<offset_t>(::cista::convert_endian<MODE>(*ptr));
    static_assert(is_mode_disabled(MODE, mode::_CONST),
                  "raw pointer deserialize is not const");
    *ptr = offset == NULLPTR_OFFSET
               ? nullptr
               : reinterpret_cast<Ptr*>(
                     checked_addition(reinterpret_cast<offset_t>(ptr), offset));
  }

  template <typename T>
  constexpr static std::size_t type_size() noexcept {
    using Type = decay_t<T>;
    if constexpr (std::is_same_v<Type, void>) {
      return 0U;
    } else {
      return sizeof(Type);
    }
  }

  template <typename T>
  void check_ptr(offset_ptr<T> const& el,
                 std::size_t const size = type_size<T>()) const {
    if (el != nullptr) {
      checked_addition(el.offset_, reinterpret_cast<offset_t>(&el));
      check_ptr(el.get(), size);
    }
  }

  template <typename T>
  void check_ptr(T* el, std::size_t const size = type_size<T>()) const {
    if constexpr ((MODE & mode::UNCHECKED) == mode::UNCHECKED) {
      return;
    }

    if (el == nullptr || to_ == 0U) {
      return;
    }

    auto const pos = reinterpret_cast<intptr_t>(el);
    verify(pos >= from_, "underflow");
    verify(checked_addition(pos, static_cast<intptr_t>(size)) <= to_,
           "overflow");
    verify(
        size < static_cast<std::size_t>(std::numeric_limits<intptr_t>::max()),
        "size out of bounds");

    if constexpr (!std::is_same_v<std::remove_const_t<T>, void>) {
      verify((pos & static_cast<intptr_t>(std::alignment_of<decay_t<T>>() -
                                          1U)) == 0U,
             "ptr alignment");
    }
  }

  static void check_bool(bool const& b) {
    auto const val = *reinterpret_cast<std::uint8_t const*>(&b);
    verify(val <= 1U, "valid bool");
  }

  void require(bool condition, char const* msg) const {
    if constexpr ((MODE & mode::UNCHECKED) == mode::UNCHECKED) {
      return;
    }

    verify(condition, msg);
  }

  intptr_t from_, to_;
};

namespace detail {
// Its address identifies T. (Not const: linkers can merge equal constants.)
template <typename T>
inline char type_id_v{};
}  // namespace detail

template <mode Mode>
struct deep_check_context : public deserialization_context<Mode> {
  using parent = deserialization_context<Mode>;

  using parent::parent;

  template <typename T>
  bool add_checked(T const* v) const {
    return checked_
        .emplace(reinterpret_cast<std::uintptr_t>(&detail::type_id_v<T>),
                 static_cast<void const*>(v))
        .second;
  }

  std::set<std::pair<std::uintptr_t, void const*>> mutable checked_;
};

template <typename T, mode const Mode = mode::NONE>
void check(std::uint8_t const* const from, std::uint8_t const* const to) {
  verify(to - from > data_start(Mode), "invalid range");

  if constexpr ((Mode & mode::WITH_VERSION) == mode::WITH_VERSION) {
    verify(convert_endian<Mode>(*reinterpret_cast<hash_t const*>(from)) ==
               type_hash<T>(),
           "invalid version");
  } else if constexpr ((Mode & mode::WITH_STATIC_VERSION) ==
                       mode::WITH_STATIC_VERSION) {
    constexpr auto const expected = static_type_hash<T>();
    verify(convert_endian<Mode>(*reinterpret_cast<hash_t const*>(from)) ==
               expected,
           "invalid static version");
  } else if constexpr ((Mode & mode::WITH_SCHEMA_HASH) ==
                       mode::WITH_SCHEMA_HASH) {
#if CISTA_HAS_REFLECTION
    constexpr auto const expected = schema_hash_v<std::remove_cv_t<T>>;
    verify(convert_endian<Mode>(*reinterpret_cast<hash_t const*>(from)) ==
               expected,
           "invalid schema hash");
#else
    static_assert(is_mode_disabled(Mode, mode::WITH_SCHEMA_HASH),
                  "WITH_SCHEMA_HASH needs reflection; read such buffers "
                  "with SKIP_VERSION");
#endif
  }

  if constexpr ((Mode & mode::WITH_INTEGRITY) == mode::WITH_INTEGRITY) {
    verify(convert_endian<Mode>(*reinterpret_cast<std::uint64_t const*>(
               from + integrity_start(Mode))) ==
               hash(std::string_view{
                   reinterpret_cast<char const*>(from + data_start(Mode)),
                   static_cast<std::size_t>(to - from - data_start(Mode))}),
           "invalid checksum");
  }
}

// --- GENERIC ---
template <typename Ctx, typename T>
detail::generic_tag convert_endian_and_ptr(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  if constexpr (std::is_pointer_v<Type>) {
    c.deserialize_ptr(el);
  } else if constexpr (std::numeric_limits<Type>::is_integer) {
    c.convert_endian(*el);
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
  }
  return {};
}

template <typename Ctx, typename T>
detail::generic_tag check_state(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  if constexpr (std::is_pointer_v<Type> && !std::is_same_v<Type, void*>) {
    c.check_ptr(*el);
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
  }
  return {};
}

template <typename Ctx, typename T, typename Fn>
detail::generic_tag recurse(Ctx& c, T* el, Fn&& fn) {
  using Type = decay_t<T>;
  if constexpr (is_indexed_v<Type>) {
    fn(static_cast<typename T::value_type*>(el));
  } else if constexpr (to_tuple_works_v<Type>) {
    for_each_ptr_field(*el, [&](auto& f) { fn(f); });
  } else if constexpr (is_mode_enabled(Ctx::MODE, mode::_PHASE_II) &&
                       std::is_pointer_v<Type>) {
    if (*el != nullptr && c.add_checked(el)) {
      fn(*el);
    }
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
    CISTA_UNUSED_PARAM(fn)
  }
  return {};
}

template <typename Ctx, typename T>
detail::generic_tag deserialize(Ctx const& c, T* el);

namespace detail {

template <typename Ctx, typename T>
void deserialize_checked(Ctx const& c, T* el);

// Deserializes a child of a Parent whose own checks have passed.
template <typename Parent, typename Ctx, typename T>
void deserialize_child(Ctx const& c, T* el) {
  if constexpr (std::is_void_v<T> || !des_children_checked_v<Ctx, Parent>) {
    deserialize(c, el);
  } else if constexpr (std::is_same_v<decltype(deserialize(c, el)),
                                      generic_tag>) {
    deserialize_checked(c, el);
  } else {
    deserialize(c, el);  // a user overload
  }
}

// Deserializes a pointer member of a Cista container. Object says whether the
// container itself is known to lie in the buffer: the engine has checked it
// (object_checked), a user who calls convert_endian_and_ptr directly may not
// have (object_unchecked).
template <typename Object, typename Ctx, typename T>
void deserialize_own_field(Ctx const& c, T* el, Object) {
  if constexpr (std::is_same_v<Object, object_checked>) {
    deserialize_child<member_of_struct>(c, el);
  } else {
    deserialize(c, el);
  }
}

}  // namespace detail

template <typename Ctx, typename T>
detail::generic_tag deserialize(Ctx const& c, T* el) {
  c.check_ptr(el);
  detail::deserialize_checked(c, el);
  return {};
}

#if CISTA_HAS_REFLECTION
namespace detail {

// The members of *el lie inside *el, whoever overloads its hooks.
template <typename Ctx, typename T>
void deserialize_members(Ctx const& c, T* el) {
  template for (constexpr auto m : fields_v<T>) {
    if constexpr (!des_verbatim_v<Ctx, field_type_t<m>>) {
      deserialize_child<member_of_struct>(c, &(el->[:m:]));
    }
  }
}

// The checks that annotations on the members of T ask for.
template <typename Ctx, typename T>
void check_enum_members(Ctx const& c, T const& el) {
  template for (constexpr auto m : fields_v<T>) {
    constexpr auto const checks = enum_member_checks(m);
    if constexpr (checks.any()) {
      check_enum<checks>(c, el.[:m:]);
    }
  }
  template for (constexpr auto m : bit_fields_v<T>) {
    constexpr auto const checks = enum_member_checks(m);
    if constexpr (checks.any()) {
      check_enum<checks>(
          c, static_cast<std::remove_cv_t<field_type_t<m>>>(el.[:m:]));
    }
  }
}

}  // namespace detail
#endif

// *el lies inside the buffer and is aligned.
template <typename Ctx, typename T>
void detail::deserialize_checked(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  if constexpr (std::is_array_v<Type>) {
    // C-array member: element by element. The generic hooks cannot be
    // instantiated for an array type.
    if constexpr (!detail::des_verbatim_v<Ctx, std::remove_extent_t<Type>>) {
      for (auto& entry : *el) {
        detail::deserialize_child<Type>(c, &entry);
      }
    }
  } else {
    if constexpr (is_mode_disabled(Ctx::MODE, mode::_PHASE_II)) {
      if constexpr (detail::converts_own_fields_v<Ctx, Type>) {
        convert_own_fields(c, el, detail::object_checked{});
      } else {
        convert_endian_and_ptr(c, el);
      }
    }
    if constexpr (is_mode_disabled(Ctx::MODE, mode::UNCHECKED)) {
      check_state(c, el);
    }
#if CISTA_HAS_REFLECTION
    if constexpr (detail::des_enum_type_checks_v<Ctx, Type>) {
      using value_t = detail::enum_value<Type>;
      detail::check_enum<detail::enum_type_checks_v<typename value_t::type>>(
          c, value_t::get(*el));
    }
#endif
    // A container's check_state validates its complete element buffer and
    // its alignment, and the check_ptr of a struct covers all its members.
    // Children that need no conversion, no check and no visit are skipped.
    if constexpr (detail::is_verbatim_integer_vector<Type, Ctx::MODE>::value ||
                  detail::des_skip_children<Ctx, Type>()) {
#if CISTA_HAS_REFLECTION
    } else if constexpr (detail::is_generic_recurse_v<Ctx, Type> &&
                         !is_indexed_v<Type> &&
                         detail::is_reflected_aggregate_v<Type>) {
      detail::check_members<Ctx, Type>();
      detail::deserialize_members(c, el);
      if constexpr (detail::des_enum_member_checks_v<Ctx, Type>) {
        detail::check_enum_members(c, *el);
      }
#endif
    } else {
      // With a user overload for Type, nobody has checked the children yet:
      // then even verbatim ones are visited, for their bounds check.
      recurse(c, el, [&](auto* entry) {
        if constexpr (detail::has_user_load_hooks_v<Ctx, Type> ||
                      !detail::des_verbatim_v<
                          Ctx, std::remove_pointer_t<decltype(entry)>>) {
          detail::deserialize_child<Type>(c, entry);
        }
      });
    }
  }
}

// --- PAIR<A,B> ---
template <typename Ctx, typename A, typename B, typename Fn>
detail::cista_overload recurse(Ctx&, pair<A, B>* el, Fn&& fn) {
  fn(&el->first);
  fn(&el->second);
  return detail::cista_overload();
}

template <typename Ctx, typename A, typename B, typename Fn>
detail::cista_overload recurse(Ctx&, std::pair<A, B>* el, Fn&& fn) {
  fn(&el->first);
  fn(&el->second);
  return detail::cista_overload();
}

// --- OFFSET_PTR<T> ---
template <typename Ctx, typename T>
detail::cista_overload convert_endian_and_ptr(Ctx const& c, offset_ptr<T>* el) {
  c.convert_endian(el->offset_);
  return detail::cista_overload();
}

template <typename Ctx, typename T>
detail::cista_overload check_state(Ctx const& c, offset_ptr<T>* el) {
  c.check_ptr(*el);
  return detail::cista_overload();
}

template <typename Ctx, typename T, typename Fn>
detail::cista_overload recurse(Ctx& c, offset_ptr<T>* el, Fn&& fn) {
  if constexpr (is_mode_enabled(Ctx::MODE, mode::_PHASE_II)) {
    if (*el != nullptr && c.add_checked(el)) {
      fn(static_cast<T*>(*el));
    }
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
    CISTA_UNUSED_PARAM(fn)
  }
  return detail::cista_overload();
}

// --- VECTOR<T> ---
namespace detail {
template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType, typename Object>
void convert_own_fields(Ctx const& c,
                        basic_vector<T, Ptr, Indexed, TemplateSizeType>* el,
                        Object object) {
  detail::deserialize_own_field(c, &el->el_, object);
  c.convert_endian(el->allocated_size_);
  c.convert_endian(el->used_size_);
}
}  // namespace detail

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType>
detail::cista_overload convert_endian_and_ptr(
    Ctx const& c, basic_vector<T, Ptr, Indexed, TemplateSizeType>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::cista_overload();
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType>
detail::cista_overload check_state(
    Ctx const& c, basic_vector<T, Ptr, Indexed, TemplateSizeType>* el) {
  c.check_ptr(el->el_,
              checked_multiplication(
                  static_cast<std::size_t>(el->allocated_size_), sizeof(T)));
  c.check_bool(el->self_allocated_);
  c.require(!el->self_allocated_, "vec self-allocated");
  c.require(el->allocated_size_ == el->used_size_, "vec size mismatch");
  c.require((el->size() == 0U) == (el->el_ == nullptr), "vec size=0 <=> ptr=0");
  return detail::cista_overload();
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType, typename Fn>
detail::cista_overload recurse(
    Ctx&, basic_vector<T, Ptr, Indexed, TemplateSizeType>* el, Fn&& fn) {
  for (auto& m : *el) {  // NOLINT(clang-analyzer-core.NullDereference)
    fn(&m);
  }
  return detail::cista_overload();
}

// --- CSTRING ---
namespace detail {
template <typename Ctx, typename Ptr, typename Object>
void convert_own_fields(Ctx const& c, generic_cstring<Ptr>* el, Object object) {
  if (!el->is_short()) {
    detail::deserialize_own_field(c, &el->h_.ptr_, object);
    c.convert_endian(el->h_.size_);
  }
}
}  // namespace detail

template <typename Ctx, typename Ptr>
detail::cista_overload convert_endian_and_ptr(Ctx const& c,
                                              generic_cstring<Ptr>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload check_state(Ctx const& c, generic_cstring<Ptr>* el) {
  if (!el->is_short()) {
    c.require(el->h_.ptr_ != nullptr, "cstring: heap mode needs data");
    // The serializer writes the characters and a terminating zero.
    c.check_ptr(el->h_.ptr_,
                checked_addition(static_cast<std::size_t>(el->h_.size_),
                                 std::size_t{1U}));
    c.check_bool(el->h_.self_allocated_);
    c.require(!el->h_.self_allocated_, "cstring self-allocated");
    c.require(el->h_.ptr_[el->h_.size_] == '\0', "cstring terminator");
  }
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload convert_endian_and_ptr(Ctx const& c,
                                              basic_cstring<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_cstring<Ptr>*>(el));
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload check_state(Ctx const& c, basic_cstring<Ptr>* el) {
  check_state(c, static_cast<generic_cstring<Ptr>*>(el));
  return detail::cista_overload();
}

// --- STRING ---
namespace detail {
template <typename Ctx, typename Ptr, typename Object>
void convert_own_fields(Ctx const& c, generic_string<Ptr>* el, Object object) {
  if (*reinterpret_cast<std::uint8_t const*>(&el->s_.is_short_) == 0U) {
    detail::deserialize_own_field(c, &el->h_.ptr_, object);
    c.convert_endian(el->h_.size_);
  }
}
}  // namespace detail

template <typename Ctx, typename Ptr>
detail::cista_overload convert_endian_and_ptr(Ctx const& c,
                                              generic_string<Ptr>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload check_state(Ctx const& c, generic_string<Ptr>* el) {
  c.check_bool(el->s_.is_short_);
  if (!el->is_short()) {
    c.check_ptr(el->h_.ptr_,
                el->h_.size_ * sizeof(typename generic_string<Ptr>::CharT));
    c.check_bool(el->h_.self_allocated_);
    c.require(!el->h_.self_allocated_, "string self-allocated");
    c.require((el->h_.size_ == 0) == (el->h_.ptr_ == nullptr),
              "str size=0 <=> ptr=0");
  }
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr, typename Fn>
detail::cista_overload recurse(Ctx&, generic_string<Ptr>* el, Fn&& fn) {
  using Type = generic_string<Ptr>;
  if constexpr (sizeof(typename Type::CharT) > 1) {
    typename Type::CharT* s = el->data();
    std::size_t const size = static_cast<std::size_t>(el->size());
    for (std::size_t i = 0; i < size; ++i) {
      fn(&s[i]);
    }
  }
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload convert_endian_and_ptr(Ctx const& c,
                                              basic_string<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_string<Ptr>*>(el));
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload check_state(Ctx const& c, basic_string<Ptr>* el) {
  check_state(c, static_cast<generic_string<Ptr>*>(el));
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr, typename Fn>
detail::cista_overload recurse(Ctx& c, basic_string<Ptr>* el, Fn&& fn) {
  recurse(c, static_cast<generic_string<Ptr>*>(el), fn);
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload convert_endian_and_ptr(Ctx const& c,
                                              basic_string_view<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_string<Ptr>*>(el));
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr>
detail::cista_overload check_state(Ctx const& c, basic_string_view<Ptr>* el) {
  check_state(c, static_cast<generic_string<Ptr>*>(el));
  return detail::cista_overload();
}

template <typename Ctx, typename Ptr, typename Fn>
detail::cista_overload recurse(Ctx& c, basic_string_view<Ptr>* el, Fn&& fn) {
  recurse(c, static_cast<generic_string<Ptr>*>(el), fn);
  return detail::cista_overload();
}

// --- UNIQUE_PTR<T> ---
namespace detail {
template <typename Ctx, typename T, typename Ptr, typename Object>
void convert_own_fields(Ctx const& c, basic_unique_ptr<T, Ptr>* el,
                        Object object) {
  detail::deserialize_own_field(c, &el->el_, object);
}
}  // namespace detail

template <typename Ctx, typename T, typename Ptr>
detail::cista_overload convert_endian_and_ptr(Ctx const& c,
                                              basic_unique_ptr<T, Ptr>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::cista_overload();
}

template <typename Ctx, typename T, typename Ptr>
detail::cista_overload check_state(Ctx const& c, basic_unique_ptr<T, Ptr>* el) {
  c.check_bool(el->self_allocated_);
  c.require(!el->self_allocated_, "unique_ptr self-allocated");
  return detail::cista_overload();
}

template <typename Ctx, typename T, typename Ptr, typename Fn>
detail::cista_overload recurse(Ctx&, basic_unique_ptr<T, Ptr>* el, Fn&& fn) {
  if (el->el_ != nullptr) {
    fn(static_cast<T*>(el->el_));
  }
  return detail::cista_overload();
}

// --- MUTABLE_FWS_MULTIMAP<T> ---
template <typename Ctx, typename T, typename SizeType,
          template <typename> typename Vec, std::size_t Log2MaxEntriesPerBucket,
          typename Fn>
detail::cista_overload recurse(
    Ctx&,
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>* el,
    Fn&& fn) {
  fn(&el->index_);
  fn(&el->data_);
  fn(&el->free_buckets_);
  fn(&el->element_count_);
  return detail::cista_overload();
}

// --- HASH_STORAGE<T> ---
namespace detail {
template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq,
          typename Object>
void convert_own_fields(Ctx const& c,
                        hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el,
                        Object object) {
  detail::deserialize_own_field(c, &el->entries_, object);
  detail::deserialize_own_field(c, &el->ctrl_, object);
  c.convert_endian(el->size_);
  c.convert_endian(el->capacity_);
  c.convert_endian(el->growth_left_);
}
}  // namespace detail

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
detail::cista_overload convert_endian_and_ptr(
    Ctx const& c, hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::cista_overload();
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
detail::cista_overload check_state(
    Ctx const& c, hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el) {
  using Type = decay_t<remove_pointer_t<decltype(el)>>;
  c.require(el->ctrl_ != nullptr, "hash storage: ctrl must be set");
  c.check_ptr(
      el->entries_,
      checked_addition(
          checked_multiplication(
              el->capacity_, static_cast<typename Type::size_type>(sizeof(T))),
          checked_addition(el->capacity_, 1U, Type::WIDTH)));
  c.check_ptr(el->ctrl_, checked_addition(el->capacity_, 1U, Type::WIDTH));
  c.require(
      el->entries_ == nullptr ||
          reinterpret_cast<std::uint8_t const*>(ptr_cast(el->ctrl_)) ==
              reinterpret_cast<std::uint8_t const*>(ptr_cast(el->entries_)) +
                  checked_multiplication(
                      static_cast<std::size_t>(el->capacity_), sizeof(T)),
      "hash storage: entries!=null -> ctrl = entries+capacity");
  c.require(
      (el->entries_ == nullptr) == (el->capacity_ == 0U && el->size_ == 0U),
      "hash storage: entries=null <=> size=capacity=0");

  c.check_bool(el->self_allocated_);
  c.require(!el->self_allocated_, "hash storage: self-allocated");

  c.require(el->ctrl_[el->capacity_] == Type::END,
            "hash storage: end ctrl byte");
  c.require(std::all_of(ptr_cast(el->ctrl_),
                        ptr_cast(el->ctrl_) + el->capacity_ + 1U + Type::WIDTH,
                        [](typename Type::ctrl_t const ctrl) {
                          return Type::is_empty(ctrl) ||
                                 Type::is_deleted(ctrl) ||
                                 Type::is_full(ctrl) ||
                                 ctrl == Type::ctrl_t::END;
                        }),
            "hash storage: ctrl bytes must be empty or deleted or full");

  using st_t = typename Type::size_type;
  auto [total_empty, total_full, total_deleted, total_growth_left] =
      std::accumulate(
          ptr_cast(el->ctrl_), ptr_cast(el->ctrl_) + el->capacity_,
          std::tuple{st_t{0U}, st_t{0U}, st_t{0U}, st_t{0}},
          [&](std::tuple<st_t, st_t, st_t, st_t> const acc,
              typename Type::ctrl_t const& ctrl) {
            auto const [empty, full, deleted, growth_left] = acc;
            return std::tuple{
                Type::is_empty(ctrl) ? empty + 1 : empty,
                Type::is_full(ctrl) ? full + 1 : full,
                Type::is_deleted(ctrl) ? deleted + 1 : deleted,
                (Type::is_empty(ctrl) && el->was_never_full(static_cast<st_t>(
                                             &ctrl - el->ctrl_))
                     ? growth_left + 1
                     : growth_left)};
          });

  c.require(el->size_ == total_full, "hash storage: size");
  c.require(total_empty + total_full + total_deleted == el->capacity_,
            "hash storage: empty + full + deleted = capacity");
  c.require(std::min(Type::capacity_to_growth(el->capacity_) - el->size_,
                     total_growth_left) <= el->growth_left_,
            "hash storage: growth left");
  return detail::cista_overload();
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq,
          typename Fn>
detail::cista_overload recurse(
    Ctx&, hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el, Fn&& fn) {
  for (auto& m : *el) {
    fn(&m);
  }
  return detail::cista_overload();
}

// --- BITSET<SIZE> ---
template <typename Ctx, std::size_t Size, typename Fn>
detail::cista_overload recurse(Ctx&, bitset<Size>* el, Fn&& fn) {
  fn(&el->blocks_);
  return detail::cista_overload();
}

// --- ARRAY<T> ---
template <typename Ctx, typename T, std::size_t Size, typename Fn>
detail::cista_overload recurse(Ctx&, array<T, Size>* el, Fn&& fn) {
  for (auto& m : *el) {
    fn(&m);
  }
  return detail::cista_overload();
}

// --- VARIANT<T...> ---
template <typename Ctx, typename... T>
detail::cista_overload convert_endian_and_ptr(Ctx const& c, variant<T...>* el) {
  c.convert_endian(el->idx_);
  return detail::cista_overload();
}

template <typename Ctx, typename Fn, typename... T>
detail::cista_overload recurse(Ctx&, variant<T...>* el, Fn&& fn) {
  el->apply([&](auto&& t) { fn(&t); });
  return detail::cista_overload();
}

template <typename Ctx, typename... T>
detail::cista_overload check_state(Ctx const& c, variant<T...>* el) {
  c.require(el->index() < sizeof...(T), "variant index");
  return detail::cista_overload();
}

// --- OPTIONAL<T> ---
template <typename Ctx, typename T>
detail::cista_overload check_state(Ctx const& c, optional<T>* el) {
  c.check_bool(el->valid_);
  return detail::cista_overload();
}

template <typename Ctx, typename Fn, typename T>
detail::cista_overload recurse(Ctx&, optional<T>* el, Fn&& fn) {
  if (el->valid_) {
    fn(&(el->value()));
  }
  return detail::cista_overload();
}

// --- TUPLE<T...> ---
template <typename Ctx, typename Fn, typename... T>
detail::cista_overload recurse(Ctx&, tuple<T...>* el, Fn&& fn) {
  cista::apply([&](auto&&... args) { (fn(&args), ...); }, *el);
  return detail::cista_overload();
}

// --- TIMEPOINT ---
template <typename Ctx, typename Clock, typename Dur>
detail::cista_overload convert_endian_and_ptr(
    Ctx const& c, std::chrono::time_point<Clock, Dur>* el) {
  c.convert_endian(*reinterpret_cast<typename Dur::rep*>(el));
  return detail::cista_overload();
}

// --- DURATION ---
template <typename Ctx, typename Rep, typename Period>
detail::cista_overload convert_endian_and_ptr(
    Ctx const& c, std::chrono::duration<Rep, Period>* el) {
  c.convert_endian(*reinterpret_cast<Rep*>(el));
  return detail::cista_overload();
}

template <typename T, mode const Mode = mode::NONE>
T* deserialize(std::uint8_t* from, std::uint8_t* to = nullptr) {
  if constexpr (is_mode_enabled(Mode, mode::CAST)) {
    CISTA_UNUSED_PARAM(to)
    return reinterpret_cast<T*>(from);
  } else {
    check<T, Mode>(from, to);
    auto const el = reinterpret_cast<T*>(from + data_start(Mode));

    deserialization_context<Mode> c{from, to};
    deserialize(c, el);

    if constexpr ((Mode & mode::DEEP_CHECK) == mode::DEEP_CHECK) {
      using deep_context = deep_check_context<Mode | mode::_PHASE_II>;
      if constexpr (detail::needs_second_pass_v<deep_context, decay_t<T>>) {
        deep_context c1{from, to};
        deserialize(c1, el);
      }
    }

    return el;
  }
}

template <typename T, mode const Mode = mode::NONE>
T const* deserialize(std::uint8_t const* from,
                     std::uint8_t const* to = nullptr) {
  static_assert(!endian_conversion_necessary<Mode>(), "cannot be const");
  return deserialize<T, Mode | mode::_CONST>(const_cast<std::uint8_t*>(from),
                                             const_cast<std::uint8_t*>(to));
}

template <typename T, mode const Mode = mode::NONE, typename CharT>
T const* deserialize(CharT const* from, CharT const* to = nullptr) {
  static_assert(sizeof(CharT) == 1U, "byte size entries");
  return deserialize<T, Mode>(reinterpret_cast<std::uint8_t const*>(from),
                              reinterpret_cast<std::uint8_t const*>(to));
}

template <typename T, mode const Mode = mode::NONE, typename CharT>
T* deserialize(CharT* from, CharT* to = nullptr) {
  static_assert(sizeof(CharT) == 1U, "byte size entries");
  return deserialize<T, Mode>(reinterpret_cast<std::uint8_t*>(from),
                              reinterpret_cast<std::uint8_t*>(to));
}

template <typename T, mode const Mode = mode::NONE>
T const* deserialize(std::string_view c) {
  return deserialize<T const, Mode>(&c[0], &c[0] + c.size());
}

template <typename T, mode const Mode = mode::NONE, typename Container>
auto deserialize(Container& c) {
  return deserialize<T, Mode>(&c[0], &c[0] + c.size());
}

template <typename T, mode const Mode = mode::NONE>
T* unchecked_deserialize(std::uint8_t* from, std::uint8_t* to = nullptr) {
  return deserialize<T, Mode | mode::UNCHECKED>(from, to);
}

template <typename T, mode const Mode = mode::NONE, typename Container>
T* unchecked_deserialize(Container& c) {
  return unchecked_deserialize<T, Mode>(&c[0], &c[0] + c.size());
}

template <typename T, mode const Mode = mode::NONE>
T copy_from_potentially_unaligned(std::string_view buf) {
  struct aligned {
    explicit aligned(std::string_view buf)
        : mem_{static_cast<std::uint8_t*>(
              CISTA_ALIGNED_ALLOC(sizeof(max_align_t), buf.size()))} {
      verify(mem_ != nullptr, "failed to allocate aligned memory");
      std::memcpy(mem_, buf.data(), buf.size());
    }
    ~aligned() { CISTA_ALIGNED_FREE(sizeof(max_align_t), mem_); }
    std::uint8_t* mem_;
  };

  auto const is_already_aligned =
      (reinterpret_cast<std::uintptr_t>(buf.data()) % sizeof(max_align_t)) ==
      0U;
  if (is_already_aligned) {
    return *deserialize<T, Mode>(buf);
  }
  auto copy = aligned{buf};
  return *deserialize<T, Mode>(copy.mem_, copy.mem_ + buf.size());
}

namespace raw {
using cista::deserialize;
using cista::unchecked_deserialize;
}  // namespace raw

namespace offset {
using cista::deserialize;
using cista::unchecked_deserialize;
}  // namespace offset

}  // namespace cista
