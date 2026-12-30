#pragma once

#include <chrono>
#include <cstdint>
#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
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
#include "cista/engine/overload_tags.h"
#include "cista/engine/padding.h"
#include "cista/engine/save_analysis.h"
#include "cista/exception.h"
#include "cista/free_self_allocated.h"
#include "cista/hash.h"
#include "cista/mmap.h"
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
  // False positive: the destructor takes the address of node_ out again.
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdangling-pointer"
#endif
  protect_shared_bytes(Ctx& c, byte_range const* ranges, std::size_t const n,
                       offset_t const pos)
      : c_{c}, node_{ranges, n, pos, c.protected_} {
    if (n != 0U) {
      c_.protected_ = &node_;
    }
  }
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12
#pragma GCC diagnostic pop
#endif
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
  if ((n & 4U) != 0U) {
    c.write(pos, std::uint32_t{0U});
    pos += 4;
  }
  if ((n & 2U) != 0U) {
    c.write(pos, std::uint16_t{0U});
    pos += 2;
  }
  if ((n & 1U) != 0U) {
    c.write(pos, std::uint8_t{0U});
  }
}

// Zeros the bytes from `from` to the next range, unless `from` is in a range.
template <typename Ctx, std::size_t N, std::size_t... I>
void zero_gap_at(Ctx& c, offset_t const pos, std::size_t const size,
                 std::array<byte_range, N> const& ranges,
                 std::size_t const from, std::index_sequence<I...>) {
  if (from < size && !(ranges[I].contains(from) || ...)) {
    auto to = size;
    ((to = ranges[I].offset_ > from ? std::min(to, ranges[I].offset_) : to),
     ...);
    write_zeros(c, pos + static_cast<offset_t>(from), to - from);
  }
}

// write_zeros for longer ranges whose size is only known at run time: at most
// two writes for less than 2 * Block bytes, instead of one per 8 bytes. In a
// file, every write is a seek, too. The last block may overlap the one before.
template <std::size_t Block, typename Ctx>
void write_zero_blocks(Ctx& c, offset_t const pos, std::size_t const n) {
  if constexpr (Block <= sizeof(std::uint64_t)) {
    write_zeros(c, pos, n);
  } else {
    if (n < Block) {
      write_zero_blocks<Block / 2U>(c, pos, n);
    } else if (c.protected_ != nullptr) {
      write_zeros(c, pos, n);
    } else {
      constexpr auto const zeros = std::array<std::uint8_t, Block>{};
      auto i = std::size_t{0U};
      for (; n - i >= Block; i += Block) {
        c.write(pos + static_cast<offset_t>(i), zeros);
      }
      if (i != n) {
        c.write(pos + static_cast<offset_t>(n - Block), zeros);
      }
    }
  }
}

template <typename Ctx, std::size_t N, std::size_t... I>
void zero_few_gaps(Ctx& c, offset_t const pos, std::size_t const size,
                   std::array<byte_range, N> const& ranges,
                   std::index_sequence<I...> const seq) {
  zero_gap_at(c, pos, size, ranges, 0U, seq);
  (zero_gap_at(c, pos, size, ranges, ranges[I].offset_ + ranges[I].size_, seq),
   ...);
}

// Zeros every byte of [pos, pos + size) that lies in none of the ranges.
template <typename Ctx, std::size_t N>
void zero_gaps(Ctx& c, offset_t const pos, std::size_t const size,
               std::array<byte_range, N> ranges) {
  if constexpr (N <= 8U) {
    // A gap can only begin where a range ends. Unrolled: the ranges are
    // constants after inlining, so only the writes are left.
    zero_few_gaps(c, pos, size, ranges, std::make_index_sequence<N>{});
  } else {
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

// The bytes of *origin that the members in a tuple of references occupy.
template <typename T, typename... Members>
std::array<byte_range, sizeof...(Members)> ranges_of(
    T const* origin, std::tuple<Members...> const& members) {
  auto const range = [&](auto const& member) {
    auto const offset = static_cast<std::size_t>(
        offset_between(origin, std::addressof(member)));
    // cista_members() can refer to anything, also outside of *origin.
    return offset < sizeof(T) ? byte_range{offset, sizeof(member)}
                              : byte_range{0U, 0U};
  };
  return std::apply(
      [&](auto const&... member) {
        return std::array<byte_range, sizeof...(Members)>{range(member)...};
      },
      members);
}

template <std::size_t N, std::size_t M, std::size_t... I, std::size_t... J>
std::array<byte_range, N + M> concat(std::array<byte_range, N> const& a,
                                     std::array<byte_range, M> const& b,
                                     std::index_sequence<I...>,
                                     std::index_sequence<J...>) {
  return {a[I]..., b[J]...};
}

template <std::size_t N, std::size_t M>
std::array<byte_range, N + M> concat(std::array<byte_range, N> const& a,
                                     std::array<byte_range, M> const& b) {
  return concat(a, b, std::make_index_sequence<N>{},
                std::make_index_sequence<M>{});
}

template <typename T>
auto unlisted_ranges_of(T const* origin) {
  return ranges_of(origin, const_cast<T*>(origin)->cista_unlisted_members());
}

// Calls fn(range) for the bytes inside a member at `from` that belong to a
// member of *origin that cista_members() does not list: the member would take
// them for its padding.
template <typename T, typename Member, typename Fn>
void for_each_unlisted_range(T const* origin, std::size_t const from, Fn&& fn) {
  CISTA_UNUSED_PARAM(origin)
  CISTA_UNUSED_PARAM(from)
  CISTA_UNUSED_PARAM(fn)
  if constexpr (!may_share_bytes<T>()) {
    // Nothing to do.
  } else if constexpr (knows_padding_v<T> && knows_padding_v<Member>) {
    if constexpr (!std::has_unique_object_representations_v<Member>) {
      for (auto const& p : padding_bytes<Member>()) {
        for (auto i = from + p.offset_; i != from + p.offset_ + p.size_; ++i) {
          if (i < sizeof(T) && !is_padding_byte<T>(i)) {
            fn(byte_range{i, 1U});
          }
        }
      }
    }
  } else if constexpr (has_unlisted_members_v<T>) {
    std::apply(
        [&](auto const&... range) {
          ((range.offset_ > from && range.offset_ < from + sizeof(Member)
                ? fn(range)
                : void()),
           ...);
        },
        unlisted_ranges_of(origin));
  } else if constexpr (std::is_base_of_v<Member, T>) {
    // Nobody knows: leave the bytes alone that can be the tail padding.
    constexpr auto const tail = std::min(alignof(Member) - 1U, sizeof(Member));
    fn(byte_range{from + sizeof(Member) - tail, tail});
  }
}

// Run-time version of shared_bytes_of, for types that are read without
// reflection and for cista_members() types: calls fn(range) for the bytes
// inside `member` that belong to other members of *origin (a base class in the
// list that cista_members() returns, [[no_unique_address]] members).
template <typename T, typename Member, typename Fn>
void for_each_shared_range(T const* origin, Member const* member, Fn&& fn) {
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
        fn(byte_range{start, std::min(to, o_to) - start});
      }
    }
  });
  if constexpr (has_cista_members_v<T>) {
    for_each_unlisted_range<T, Member>(origin, from, fn);
  }
}

// Mostly a constant after inlining: false.
template <typename T, typename Member>
bool has_shared_ranges(T const* origin, Member const* member) {
  auto r = false;
  for_each_shared_range(origin, member, [&](byte_range const&) { r = true; });
  return r;
}

template <typename T, typename Member>
std::vector<byte_range> find_shared_bytes(T const* origin,
                                          Member const* member) {
  auto r = std::vector<byte_range>{};
  for_each_shared_range(origin, member,
                        [&](byte_range const& x) { r.push_back(x); });
  return r;
}

// Zeros the padding r of an object at pos, except for bytes of its members.
template <typename Ctx, std::size_t N, std::size_t... I>
void zero_outside_members(Ctx& c, offset_t const pos, byte_range const r,
                          std::array<byte_range, N> const& members,
                          std::index_sequence<I...>) {
  auto const end = r.offset_ + r.size_;
  auto const at = pos + static_cast<offset_t>(r.offset_);
  if (((r.offset_ >= members[I].offset_ &&
        end <= members[I].offset_ + members[I].size_) ||
       ...)) {
    return;  // the padding of a member, which zeros it itself
  }
  if (((r.offset_ < members[I].offset_ + members[I].size_ &&
        members[I].offset_ < end) ||
       ...)) {
    auto const guard =
        protect_shared_bytes<Ctx>{c, members.data(), members.size(), pos};
    write_zeros(c, at, r.size_);
  } else {
    write_zeros(c, at, r.size_);
  }
}

// ZERO_PADDING for a cista_members() type: zeros the padding between the listed
// members (they zero their own), as far as it is known, see padding.h.
template <typename Ctx, typename T>
void zero_unlisted_padding(Ctx& c, T const* origin, offset_t const pos) {
  if constexpr (knows_padding_v<T>) {
    auto const members = ranges_of(origin, to_tuple(*origin));
    constexpr auto const seq =
        std::make_index_sequence<std::tuple_size_v<decltype(members)>>{};
#if CISTA_HAS_REFLECTION
    // As constants, unless there are too many: see lists_padding_v.
    if constexpr (!can_clear_padding_v<T> && lists_padding_v<T>) {
      template for (constexpr auto r : padding_v<T>) {
        zero_outside_members(c, pos, r, members, seq);
      }
      return;
    }
#endif
    for (auto const& r : padding_bytes<T>()) {
      zero_outside_members(c, pos, r, members, seq);
    }
  } else if constexpr (has_unlisted_members_v<T>) {
    auto const listed = ranges_of(origin, to_tuple(*origin));
    auto const unlisted = unlisted_ranges_of(origin);
    zero_gaps(c, pos, sizeof(T), concat(listed, unlisted));
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(origin)
    CISTA_UNUSED_PARAM(pos)
  }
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

template <typename T>
consteval void check_cista_members() {
  static_assert(cista_members_error_v<T>.empty(), cista_members_error_v<T>);
}

// The members of T must not be the ones of a base class with functions of its
// own: see bypassed_base_error.
template <typename Ctx, typename T>
consteval void check_saved_bases() {
  if constexpr (type_scan_v<T>.inherits_members_) {
    static_assert(ser_bypassed_base_error_v<Ctx, T>.empty(),
                  ser_bypassed_base_error_v<Ctx, T>);
  }
}

template <typename Ctx, typename T>
consteval void check_loaded_bases() {
  if constexpr (type_scan_v<T>.inherits_members_) {
    static_assert(des_bypassed_base_error_v<Ctx, T>.empty(),
                  des_bypassed_base_error_v<Ctx, T>);
  }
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
      // Not sizeof: for a reference, that is the size of what it refers to.
      constexpr auto const bytes = extent_of(m);
      write_zeros(c, pos + static_cast<offset_t>(bytes.offset_), bytes.size_);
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

// True if every gap between the members is padding, to be written as 0. Not for
// cista_members() types: they may leave members out on purpose.
// (Not a local constant: MSVC does not accept one in an `if constexpr` inside
// of a generic lambda.)
template <typename Ctx, typename T>
inline constexpr bool zeroes_all_gaps_v =
    zero_padding_v<Ctx> && !has_cista_members_v<T>;

// Without reflection, and for cista_members() types: the offsets, the shared
// bytes and the padding are found at run time.
template <typename Ctx, typename T>
void serialize_members_at_run_time(Ctx& c, T const* origin,
                                   offset_t const pos) {
#if CISTA_HAS_REFLECTION
  if constexpr (is_cista_members_type_v<T>) {
    check_cista_members<T>();
  }
#endif
  if constexpr (zero_padding_v<Ctx> && has_cista_members_v<T>) {
    zero_unlisted_padding(c, origin, pos);
  }
  auto covered = std::size_t{0U};
  CISTA_UNUSED_PARAM(covered)
  for_each_ptr_field(*origin, [&](auto& member) {
    using Member = decay_t<std::remove_pointer_t<decay_t<decltype(member)>>>;
    auto const member_offset = offset_between(origin, member);
    if constexpr (zeroes_all_gaps_v<Ctx, T>) {
      auto const off = static_cast<std::size_t>(member_offset);
      if (off > covered) {
        write_zeros(c, pos + static_cast<offset_t>(covered), off - covered);
      }
      covered = std::max(covered, off + sizeof(*member));
    }
    if constexpr (!ser_verbatim_v<Ctx, Member>) {
      if constexpr (may_write_zeros<Ctx, Member>()) {
        if (has_shared_ranges(origin, member)) {
          serialize_protected(c, member, pos + member_offset,
                              find_shared_bytes(origin, member), pos);
          return;
        }
      }
      serialize(c, member, pos + member_offset);
    }
  });
  if constexpr (zeroes_all_gaps_v<Ctx, T>) {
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

// Serializes elements that do not exist as T{}, where zeros have been written.
template <typename T, typename Ctx>
void serialize_empty_elements(Ctx& c, std::size_t const size,
                              offset_t const pos) {
  if constexpr (!ser_verbatim_v<Ctx, T>) {
    auto const empty = T{};
    for (auto i = std::size_t{0U}; i != size; ++i) {
      serialize(c, &empty,
                pos + static_cast<offset_t>(i * serialized_size<T>()));
    }
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(size)
    CISTA_UNUSED_PARAM(pos)
  }
}

}  // namespace detail

template <typename Ctx, typename T>
detail::generic_tag<T> serialize(Ctx& c, T const* origin, offset_t const pos) {
  using Type = decay_t<T>;
  if constexpr (std::is_union_v<Type>) {
    static_assert(std::is_standard_layout_v<Type> &&
                  std::is_trivially_copyable_v<Type>);
    static_assert(!detail::holds_skipped_v<Type>,
                  "cista: a union is copied as it is, so a member marked "
                  "[[=cista::attr::skip]] inside of it would not be written "
                  "as 0; mark the union member skip, or implement serialize() "
                  "for the union");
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
      detail::check_saved_bases<Ctx, Type>();
      detail::clear_unserialized(c, origin, pos);
      detail::serialize_members(c, origin, pos);
    } else
#endif
    {
#if CISTA_BACKEND == CISTA_BACKEND_PACKS
      static_assert(detail::has_cista_members_v<Type> ||
                        !detail::inherits_container_members<Type>::value,
                    "cista: the type inherits its members from a container, "
                    "which has serialization functions of its own: they would "
                    "not be called; make the container a member, or implement "
                    "cista_members() or serialize() for the type");
#endif
      detail::serialize_members_at_run_time(c, origin, pos);
    }
  } else if constexpr (std::numeric_limits<Type>::is_integer &&
                       endian_conversion_necessary<Ctx::MODE>()) {
    c.write(pos, convert_endian<Ctx::MODE>(*origin));
  } else {
    CISTA_UNUSED_PARAM(origin)
    CISTA_UNUSED_PARAM(pos)
  }
  return detail::generic_tag<T>();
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
detail::cista_overload<basic_vector<T, Ptr, Indexed, TemplateSizeType>>
serialize(Ctx& c, basic_vector<T, Ptr, Indexed, TemplateSizeType> const* origin,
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
                sizeof(origin->el_) == sizeof(offset_t) &&
                std::has_unique_object_representations_v<Header>) {
    // One write instead of four. Not for a header with padding (small size
    // types): it would write whatever is on the stack there.
    c.write(pos,
            Header{el_offset, used_size, used_size, false, origin->__fill_0__,
                   origin->__fill_1__, origin->__fill_2__});
  } else {
    c.write(pos + cista_member_offset(Type, el_), el_offset);
    c.write(pos + cista_member_offset(Type, allocated_size_), used_size);
    c.write(pos + cista_member_offset(Type, used_size_), used_size);
    c.write(pos + cista_member_offset(Type, self_allocated_), false);
    if constexpr (detail::zero_padding_v<Ctx>) {
      constexpr auto const range = [](offset_t const off, std::size_t const n) {
        return detail::byte_range{static_cast<std::size_t>(off), n};
      };
      detail::zero_gaps(
          c, pos, sizeof(Type),
          std::array{
              range(cista_member_offset(Type, el_), sizeof(origin->el_)),
              range(cista_member_offset(Type, allocated_size_),
                    sizeof(used_size)),
              range(cista_member_offset(Type, used_size_), sizeof(used_size)),
              range(cista_member_offset(Type, self_allocated_), 1U)});
    }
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
  return detail::overload_tag(origin);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<generic_string<Ptr>> serialize(
    Ctx& c, generic_string<Ptr> const* origin, offset_t const pos) {
  using Type = generic_string<Ptr>;
  using CharT = typename Type::CharT;

  if (origin->is_short()) {
    if constexpr (sizeof(CharT) > 1U &&
                  endian_conversion_necessary<Ctx::MODE>()) {
      for (auto i = std::size_t{0U}; i != Type::short_length_limit; ++i) {
        c.write(pos + cista_member_offset(Type, s_.s_) +
                    static_cast<offset_t>(i * sizeof(CharT)),
                convert_endian<Ctx::MODE>(origin->s_.s_[i]));
      }
    }
    return detail::overload_tag(origin);
  }

  auto const start =
      (origin->h_.ptr_ == nullptr || origin->empty())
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
    if constexpr (sizeof(Type) > sizeof(origin->h_)) {
      // The layout of a short string is longer than the one of a string on the
      // heap (pointers of 4 bytes). The bytes after it are not part of the
      // string: they may still hold the characters of a short string that it
      // was before.
      detail::write_zeros(c, pos + static_cast<offset_t>(sizeof(origin->h_)),
                          sizeof(Type) - sizeof(origin->h_));
    }
    c.write(pos + cista_member_offset(Type, h_.ptr_), ptr_offset);
    c.write(pos + cista_member_offset(Type, h_.size_), size);
    c.write(pos + cista_member_offset(Type, h_.self_allocated_), false);
  }
  return detail::overload_tag(origin);
}

template <typename Ctx, typename T, typename SizeType,
          template <typename> typename Vec, std::size_t Log2MaxEntriesPerBucket>
detail::cista_overload<
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>>
serialize(Ctx& c,
          dynamic_fws_multimap_base<T, SizeType, Vec,
                                    Log2MaxEntriesPerBucket> const* origin,
          offset_t const pos) {
  using Type =
      dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>;
  if constexpr (detail::zero_padding_v<Ctx>) {
    constexpr auto const range = [](offset_t const off,
                                    std::size_t const size) {
      return detail::byte_range{static_cast<std::size_t>(off), size};
    };
    detail::zero_gaps(
        c, pos, sizeof(Type),
        std::array{
            range(cista_member_offset(Type, index_), sizeof(origin->index_)),
            range(cista_member_offset(Type, data_), sizeof(origin->data_)),
            range(cista_member_offset(Type, free_buckets_),
                  sizeof(origin->free_buckets_)),
            range(cista_member_offset(Type, element_count_),
                  sizeof(origin->element_count_))});
  }
  serialize(c, &origin->index_, pos + cista_member_offset(Type, index_));
  serialize(c, &origin->data_, pos + cista_member_offset(Type, data_));
  serialize(c, &origin->free_buckets_,
            pos + cista_member_offset(Type, free_buckets_));
  serialize(c, &origin->element_count_,
            pos + cista_member_offset(Type, element_count_));
  return detail::overload_tag(origin);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<generic_cstring<Ptr>> serialize(
    Ctx& c, generic_cstring<Ptr> const* origin, offset_t const pos) {
  using Type = generic_cstring<Ptr>;

  if (origin->is_short()) {
    return detail::overload_tag(origin);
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
  return detail::overload_tag(origin);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_string<Ptr>> serialize(
    Ctx& c, basic_string<Ptr> const* origin, offset_t const pos) {
  serialize(c, static_cast<generic_string<Ptr> const*>(origin), pos);
  return detail::overload_tag(origin);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_string_view<Ptr>> serialize(
    Ctx& c, basic_string_view<Ptr> const* origin, offset_t const pos) {
  serialize(c, static_cast<generic_string<Ptr> const*>(origin), pos);
  return detail::overload_tag(origin);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_cstring<Ptr>> serialize(
    Ctx& c, basic_cstring<Ptr> const* origin, offset_t const pos) {
  serialize(c, static_cast<generic_cstring<Ptr> const*>(origin), pos);
  return detail::overload_tag(origin);
}

template <typename Ctx, typename T, typename Ptr>
detail::cista_overload<basic_unique_ptr<T, Ptr>> serialize(
    Ctx& c, basic_unique_ptr<T, Ptr> const* origin, offset_t const pos) {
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
  return detail::overload_tag(origin);
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
detail::cista_overload<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
serialize(Ctx& c,
          hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq> const* origin,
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
    // The bytes after self_allocated_.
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
  }
  // A slot that is not in use holds what was there before: nothing, or an
  // entry that was erased, with the members that serialize() would write as 0.
  if constexpr (detail::zero_padding_v<Ctx> || detail::holds_skipped_v<T>) {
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
  return detail::overload_tag(origin);
}

template <typename Ctx, typename Rep, typename Period>
detail::cista_overload<std::chrono::duration<Rep, Period>> serialize(
    Ctx& c, std::chrono::duration<Rep, Period> const* origin,
    offset_t const pos) {
  static_assert(sizeof(origin->count()) == sizeof(*origin));
  if constexpr (endian_conversion_necessary<Ctx::MODE>()) {
    c.write(pos, convert_endian<Ctx::MODE>(origin->count()));
  }
  return detail::overload_tag(origin);
}

template <typename Ctx, typename Clock, typename Dur>
detail::cista_overload<std::chrono::time_point<Clock, Dur>> serialize(
    Ctx& c, std::chrono::time_point<Clock, Dur> const* origin,
    offset_t const pos) {
  static_assert(sizeof(origin->time_since_epoch().count()) == sizeof(*origin));
  if constexpr (endian_conversion_necessary<Ctx::MODE>()) {
    c.write(pos, convert_endian<Ctx::MODE>(origin->time_since_epoch().count()));
  }
  return detail::overload_tag(origin);
}

// cista_members() of a bitvec lists the blocks only: the number of bits is
// written here.
template <typename Ctx, typename Vec, typename Key>
detail::cista_overload<basic_bitvec<Vec, Key>> serialize(
    Ctx& c, basic_bitvec<Vec, Key> const* origin, offset_t const pos) {
  using Type = basic_bitvec<Vec, Key>;
  detail::serialize_members_at_run_time(c, origin, pos);
  if constexpr (endian_conversion_necessary<Ctx::MODE>()) {
    c.write(pos + cista_member_offset(Type, size_),
            convert_endian<Ctx::MODE>(origin->size_));
  }
  return detail::overload_tag(origin);
}

template <typename Ctx, std::size_t Size>
detail::cista_overload<bitset<Size>> serialize(Ctx& c,
                                               bitset<Size> const* origin,
                                               offset_t const pos) {
  serialize(c, &origin->blocks_, pos);
  return detail::overload_tag(origin);
}

template <typename Ctx, typename T, std::size_t Size>
detail::cista_overload<array<T, Size>> serialize(Ctx& c,
                                                 array<T, Size> const* origin,
                                                 offset_t const pos) {
  detail::serialize_elements(c, origin->data(), Size, pos);
  return detail::overload_tag(origin);
}

template <typename Ctx, typename A, typename B>
detail::cista_overload<pair<A, B>> serialize(Ctx& c, pair<A, B> const* origin,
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
  return detail::overload_tag(origin);
}

template <typename Ctx, typename A, typename B>
detail::cista_overload<std::pair<A, B>> serialize(Ctx& c,
                                                  std::pair<A, B> const* origin,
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
  return detail::overload_tag(origin);
}

template <typename Ctx, typename... T>
detail::cista_overload<variant<T...>> serialize(Ctx& c,
                                                variant<T...> const* origin,
                                                offset_t const pos) {
  using Type = decay_t<decltype(*origin)>;
  if constexpr (endian_conversion_necessary<Ctx::MODE>()) {
    c.write(pos + cista_member_offset(Type, idx_),
            convert_endian<Ctx::MODE>(origin->idx_));
  }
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
  } else if constexpr ((detail::holds_skipped_v<T> || ...)) {
    // The storage after the active alternative can hold the rest of another
    // one, with the members that its serialize() would have written as 0.
    auto active = std::size_t{0U};
    if (origin->idx_ != Type::NO_VALUE) {
      origin->apply([&](auto&& t) { active = sizeof(t); });
    }
    detail::write_zeros(c, pos + offset + static_cast<offset_t>(active),
                        sizeof(origin->storage_) - active);
  }
  origin->apply([&](auto&& t) { serialize(c, &t, pos + offset); });
  return detail::overload_tag(origin);
}

template <typename Ctx, typename T>
detail::cista_overload<optional<T>> serialize(Ctx& c, optional<T> const* origin,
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
  } else if constexpr (detail::holds_skipped_v<T>) {
    // The value that an empty optional held before, with the members that its
    // serialize() would have written as 0.
    if (!origin->valid_) {
      detail::write_zeros(c, pos + cista_member_offset(Type, storage_),
                          sizeof(T));
    }
  }
  if (origin->valid_) {
    serialize(c, &origin->value(), pos + cista_member_offset(Type, storage_));
  }
  return detail::overload_tag(origin);
}

template <typename Ctx, typename... T>
detail::cista_overload<tuple<T...>> serialize(Ctx& c, tuple<T...> const* origin,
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
  return detail::overload_tag(origin);
}

template <typename Ctx, typename T, typename Tag>
detail::cista_overload<strong<T, Tag>> serialize(Ctx& c,
                                                 strong<T, Tag> const* origin,
                                                 cista::offset_t const offset) {
  serialize(c, &origin->v_, offset);
  return detail::overload_tag(origin);
}

constexpr offset_t integrity_start(mode const m) noexcept {
  offset_t start = 0;
  if (is_mode_enabled(m, mode::_RUNTIME_VERSION) ||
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

  if constexpr (is_mode_enabled(Mode, mode::_RUNTIME_VERSION) ||
                is_mode_enabled(Mode, mode::WITH_STATIC_VERSION)) {
    static_assert(is_mode_enabled(Mode, mode::_RUNTIME_VERSION) ^
                      is_mode_enabled(Mode, mode::WITH_STATIC_VERSION),
                  "WITH_VERSION cannot be combined with WITH_STATIC_VERSION");

    if constexpr (is_mode_enabled(Mode, mode::_RUNTIME_VERSION)) {
      auto const h = convert_endian<Mode>(type_hash<decay_t<T>>());
      c.write(&h, sizeof(h));
    } else {
      constexpr auto const type_hash = static_type_hash<decay_t<T>>();
      auto const h = convert_endian<Mode>(type_hash);
      c.write(&h, sizeof(h));
    }
  }

  if constexpr (is_mode_enabled(Mode, mode::WITH_SCHEMA_HASH)) {
    static_assert(is_mode_disabled(Mode, mode::_RUNTIME_VERSION) &&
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
        to_{reinterpret_cast<intptr_t>(to)},
        unclaimed_{buffer_size()} {}

  std::size_t buffer_size() const {
    return to_ == 0U ? std::numeric_limits<std::size_t>::max()
                     : static_cast<std::size_t>(to_ - from_);
  }

  void claim(std::size_t const size) const {
    verify(size <= unclaimed_, "owned memory exceeds buffer");
    unclaimed_ -= size;
  }

  template <typename T>
  void convert_endian(T& el) const {
    if constexpr (sizeof(T) != 1U && endian_conversion_necessary<MODE>()) {
      el = ::cista::convert_endian<MODE>(el);
    }
  }

  template <typename Ptr>
  void deserialize_ptr(Ptr** ptr) const {
    static_assert(sizeof(Ptr*) == sizeof(offset_t),
                  "raw pointers stay 32bit, so cista::raw doesn't work with "
                  "CISTA_64BIT_OFFSET on 32bit platforms: use cista::offset");
    if constexpr (is_mode_disabled(MODE, mode::UNCHECKED)) {
      is_modified_ = true;
    }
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

  struct task {
    void (*fn_)(void const*, void*);
    void* el_;
  };

  static constexpr auto const kMaxDepth = 32U;

  intptr_t from_, to_;
  std::size_t mutable unclaimed_;
  std::uint32_t mutable depth_{0U};
  bool mutable is_modified_{endian_conversion_necessary<Mode>()};
  std::vector<task> mutable tasks_;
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

  template <typename Key>
  bool add_checked(void const* v) const {
    return checked_.emplace(&detail::type_id_v<Key>, v).second;
  }

  template <typename T>
  bool enter(T const* owner) const {
    return !is_following_ptrs_ || add_checked<decay_t<T>>(owner);
  }

  bool mutable is_following_ptrs_{false};
  std::vector<typename parent::task> mutable ptrs_;
  std::set<std::pair<void const*, void const*>> mutable checked_;
};

template <typename T, mode const Mode = mode::NONE>
void check(std::uint8_t const* const from, std::uint8_t const* const to) {
  verify(to - from > data_start(Mode), "invalid range");

  if constexpr ((Mode & mode::_RUNTIME_VERSION) == mode::_RUNTIME_VERSION) {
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
detail::generic_tag<T> convert_endian_and_ptr(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  if constexpr (std::is_pointer_v<Type>) {
    c.deserialize_ptr(el);
  } else if constexpr (std::numeric_limits<Type>::is_integer) {
    c.convert_endian(*el);
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
  }
  return detail::generic_tag<T>();
}

template <typename Ctx, typename T>
detail::generic_tag<T> check_state(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  if constexpr (std::is_pointer_v<Type> && !std::is_same_v<Type, void*>) {
    c.check_ptr(*el);
  } else if constexpr (std::is_same_v<Type, bool>) {
    c.check_bool(*el);
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
  }
  return detail::generic_tag<T>();
}

namespace detail {

// True if there is a function for a T that loading calls, not a generic one.
template <typename Ctx, typename T>
struct has_load_function
    : std::disjunction<overload_query::has_convert<Ctx, T>,
                       overload_query::has_check_state<Ctx, T>,
                       overload_query::has_recurse<Ctx, T>,
                       overload_query::has_deserialize<Ctx, T>> {};

// The parts of a mode for loading that also exist when saving.
constexpr mode saving_mode(mode const m) noexcept {
  return m & (mode::_RUNTIME_VERSION | mode::WITH_STATIC_VERSION |
              mode::WITH_SCHEMA_HASH | mode::WITH_INTEGRITY |
              mode::SERIALIZE_BIG_ENDIAN);
}

// True if there is a serialize() for a T, not the generic one. Loading does not
// know how the buffer was written, and a function can be limited to one target
// or mode: this asks for the targets of Cista, with what the mode for loading
// has in common with saving, with NONE, and with the mode for loading.
//
// The order matters: the question instantiates a function that returns auto,
// and no other question follows once a function is found. So the mode for
// loading, with flags that such a function may never have seen, comes last.
template <mode Mode, typename T>
struct has_serialize_in_mode
    : std::disjunction<
          overload_query::has_serialize<
              serialization_context<buf<byte_buf>, Mode>, T>,
          overload_query::has_serialize<serialization_context<file, Mode>, T>,
          overload_query::has_serialize<serialization_context<buf<mmap>, Mode>,
                                        T>> {};

template <typename Ctx, typename T>
struct has_save_function
    : std::disjunction<
          has_serialize_in_mode<saving_mode(Ctx::MODE), T>,
          has_serialize_in_mode<mode::NONE, T>,
          has_serialize_in_mode<
              Ctx::MODE & mode{~static_cast<std::underlying_type_t<mode>>(
                              mode::_CONST | mode::_PHASE_II)},
              T>> {};

// True if there is any function for a T. With one for loading, the question for
// serialize() is not asked: a serialize() that returns auto may not compile for
// the targets of Cista.
template <typename Ctx, typename T>
struct has_function
    : std::disjunction<has_load_function<Ctx, T>, has_save_function<Ctx, T>> {};

// False if nothing would load a T: Cista cannot read its members, and there is
// no function for it. Its pointers would be neither converted nor checked.
//
// With a serialize() of its own, a type is known to its author, who may have
// nothing to do when loading.
template <typename Ctx, typename T>
constexpr bool can_be_loaded() {
  if constexpr (!std::is_class_v<T> || to_tuple_works_v<T> || is_indexed_v<T> ||
                is_strong_v<T> || std::numeric_limits<T>::is_integer) {
    return true;
  } else {
    return has_function<Ctx, T>::value;
  }
}

// True if the value of the strong<> T is visited like a member: to load it, or
// to free what it has allocated since (free_self_allocated_context). The
// generic convert_endian_and_ptr converts a strong integer itself. Any function
// of the user for the strong<> itself is responsible for the value, too: it may
// have converted it already, or saved something else.
template <typename Ctx, typename T>
constexpr bool visits_strong_value() {
  if constexpr (is_strong_v<T> && !std::numeric_limits<T>::is_integer) {
    // The functions of the user are for loading: ask with a context for it.
    using load_context = std::conditional_t<
        std::is_same_v<std::remove_const_t<Ctx>, free_self_allocated_context>,
        deserialization_context<mode::NONE>, std::remove_const_t<Ctx>>;
    return !has_function<load_context, T>::value;
  } else {
    return false;
  }
}

}  // namespace detail

template <typename Ctx, typename T>
detail::generic_tag<T> deserialize(Ctx const& c, T* el);

// DEEP_CHECK visits the target of a non-owning pointer later: a long chain of
// pointers must not use up the stack.
template <typename Ctx, typename T>
void follow_ptr(Ctx const& c, T* target) {
  if constexpr (std::is_void_v<T>) {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(target)
  } else {
    if (target != nullptr &&
        c.template add_checked<decay_t<T> const*>(target)) {
      c.ptrs_.push_back({[](void const* ctx, void* x) {
                           deserialize(*static_cast<Ctx const*>(ctx),
                                       static_cast<T*>(x));
                         },
                         const_cast<void*>(static_cast<void const*>(target))});
    }
  }
}

template <typename Ctx, typename T, typename Fn>
detail::generic_tag<T> recurse(Ctx& c, T* el, Fn&& fn) {
  using Type = decay_t<T>;
  if constexpr (is_indexed_v<Type>) {
    fn(static_cast<typename T::value_type*>(el));
  } else if constexpr (detail::visits_strong_value<Ctx, Type>()) {
    fn(&el->v_);
  } else if constexpr (to_tuple_works_v<Type>) {
#if CISTA_BACKEND == CISTA_BACKEND_PACKS
    static_assert(detail::has_cista_members_v<Type> ||
                      !detail::inherits_container_members<Type>::value,
                  "cista: the type inherits its members from a container, "
                  "which has serialization functions of its own: they would "
                  "not be called; make the container a member, or implement "
                  "cista_members() or the functions for the type");
#endif
    for_each_ptr_field(*el, [&](auto& f) { fn(f); });
  } else if constexpr (is_mode_enabled(Ctx::MODE,
                                       mode::DEEP_CHECK | mode::_PHASE_II) &&
                       std::is_pointer_v<Type>) {
    CISTA_UNUSED_PARAM(fn)
    follow_ptr(c, *el);
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
    CISTA_UNUSED_PARAM(fn)
  }
  return detail::generic_tag<T>();
}

namespace detail {

template <typename Ctx, typename T>
void deserialize_checked(Ctx const& c, T* el);

template <typename Ctx, typename T>
void deserialize_children(Ctx const& c, T* el);

template <typename Ctx, typename T>
void deserialize_deferred(Ctx const& c, T* el);

template <typename Ctx, typename T>
constexpr bool skips_children() {
  return is_verbatim_integer_vector<T, Ctx::MODE>::value ||
         des_skip_children<Ctx, T>();
}

template <typename Ctx, typename T>
constexpr void check_can_be_loaded() {
#if CISTA_HAS_REFLECTION
  if constexpr (!can_be_loaded<Ctx, T>()) {
    static_assert(can_be_loaded<Ctx, T>(), loader_error_v<Ctx, T>);
  }
#else
  static_assert(can_be_loaded<Ctx, T>(),
                "cista: the type cannot be loaded, because its members cannot "
                "be read; implement cista_members() or deserialize() for it, "
                "or an empty check_state() if loading has nothing to do");
#endif
}

// Deserializes a child of a Parent whose own checks have passed.
template <typename Parent, typename Ctx, typename T>
void deserialize_child(Ctx const& c, T* el) {
  if constexpr (std::is_void_v<T> || !des_children_checked_v<Ctx, Parent>) {
    deserialize(c, el);
  } else if constexpr (calls_generic_deserialize_v<Ctx, T>) {
    deserialize_checked(c, el);
  } else {
    deserialize(c, el);  // a user overload
  }
}

// Converts a pointer member of a Cista container. Object says whether the
// container itself is known to lie in the buffer: the engine has checked it
// (object_checked), a user who calls convert_endian_and_ptr directly may not
// have (object_unchecked).
template <typename Ctx, typename T, typename Object>
void convert_own_ptr(Ctx const& c, T* el, Object) {
  if constexpr (std::is_same_v<Object, object_unchecked>) {
    c.check_ptr(el);
  }
  convert_endian_and_ptr(c, el);
}

// Deserializes the elements of an array inside of an object that has been
// checked.
template <typename Ctx, typename T>
void deserialize_elements(Ctx const& c, T* el, std::size_t const n) {
  if constexpr (!des_verbatim_v<Ctx, T>) {
    for (auto i = std::size_t{0U}; i != n; ++i) {
      deserialize_child<T[1]>(c, el + i);
    }
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
    CISTA_UNUSED_PARAM(n)
  }
}

}  // namespace detail

template <typename Ctx, typename T>
detail::generic_tag<T> deserialize(Ctx const& c, T* el) {
  if constexpr (detail::checks_object_v<decay_t<T>>) {
    c.check_ptr(el);
  }
  detail::deserialize_checked(c, el);
  return detail::generic_tag<T>();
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
  template for (constexpr auto m : checked_enum_members_v<T>) {
    constexpr auto const checks = enum_member_checks(m, has_cista_members_v<T>);
    if constexpr (std::meta::is_bit_field(m)) {
      check_enum<checks>(
          c, static_cast<std::remove_cv_t<field_type_t<m>>>(el.[:m:]));
    } else {
      check_enum<checks>(c, el.[:m:]);
    }
  }
}

// serialize() has written zeros for [[=cista::attr::skip]] members. (They are
// not cleared here: the buffer can be read-only.)
template <typename Ctx, typename T>
void check_skipped_members(Ctx const& c, T const& el) {
  auto const* const bytes =
      reinterpret_cast<std::uint8_t const*>(std::addressof(el));
  template for (constexpr auto r : skipped_bytes_v<T>) {
    auto bits = std::uint8_t{0U};
    for (auto i = r.offset_; i != r.offset_ + r.size_; ++i) {
      bits = static_cast<std::uint8_t>(bits | bytes[i]);
    }
    c.require(bits == 0U, "skipped member is not zero");
  }
  template for (constexpr auto b : bit_field_bytes_v<T>) {
    if constexpr (b.skipped_) {
      c.require((bytes[b.offset_] & ~b.keep_mask_ & 0xFFU) == 0U,
                "skipped member is not zero");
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
    detail::check_can_be_loaded<Ctx, Type>();
    if constexpr (detail::is_owner<Type>::value &&
                  is_mode_enabled(Ctx::MODE, mode::_PHASE_II)) {
      if (!c.enter(el)) {
        return;
      }
    }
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
    if constexpr (detail::is_owner<Type>::value &&
                  is_mode_disabled(Ctx::MODE, mode::UNCHECKED) &&
                  !detail::skips_children<Ctx, Type>()) {
      // Deeply nested data must not use up the stack.
      if (c.depth_ == Ctx::kMaxDepth) {
        c.tasks_.push_back({[](void const* ctx, void* x) {
                              detail::deserialize_deferred(
                                  *static_cast<Ctx const*>(ctx),
                                  static_cast<T*>(x));
                            },
                            const_cast<void*>(static_cast<void const*>(el))});
        return;
      }
      ++c.depth_;
      detail::deserialize_children(c, el);
      --c.depth_;
    } else {
      detail::deserialize_children(c, el);
    }
  }
}

template <typename Ctx, typename T>
void detail::deserialize_children(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  // A container's check_state validates its complete element buffer and
  // its alignment, and the check_ptr of a struct covers all its members.
  // Children that need no conversion, no check and no visit are skipped.
  if constexpr (detail::skips_children<Ctx, Type>()) {
#if CISTA_HAS_REFLECTION
  } else if constexpr (detail::is_generic_recurse_v<Ctx, Type> &&
                       !is_indexed_v<Type> &&
                       detail::is_reflected_aggregate_v<Type>) {
    detail::check_members<Ctx, Type>();
    detail::check_loaded_bases<Ctx, Type>();
    detail::deserialize_members(c, el);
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
#if CISTA_HAS_REFLECTION
  // Last: the conversion of a member could have changed another one.
  if constexpr (detail::is_cista_members_type_v<Type>) {
    detail::check_cista_members<Type>();
  }
  if constexpr (detail::des_enum_member_checks_v<Ctx, Type>) {
    detail::check_enum_members(c, *el);
  }
  if constexpr (detail::des_skipped_member_checks<Ctx, Type>()) {
    detail::check_skipped_members(c, *el);
  }
#endif
  // The members have to be converted first, and nothing may change them any
  // more: after a first pass that writes, this has to wait for the second one.
  if constexpr (detail::has_consistency_check_v<Type> &&
                is_mode_disabled(Ctx::MODE, mode::UNCHECKED)) {
    if (is_mode_enabled(Ctx::MODE, mode::_PHASE_II) || !c.is_modified_) {
      c.require(el->cista_is_consistent(), "inconsistent container");
    }
  }
}

// Visits the children of an owner that had to wait. Its own checks are out of
// date if something has been converted since.
template <typename Ctx, typename T>
void detail::deserialize_deferred(Ctx const& c, T* el) {
  if (is_mode_disabled(Ctx::MODE, mode::_PHASE_II) && c.is_modified_) {
    auto const unclaimed = c.unclaimed_;
    c.unclaimed_ = c.buffer_size();
    check_state(c, el);
    c.unclaimed_ = unclaimed;
  }
  detail::deserialize_children(c, el);
}

// --- PAIR<A,B> ---
template <typename Ctx, typename A, typename B, typename Fn>
detail::cista_overload<pair<A, B>> recurse(Ctx&, pair<A, B>* el, Fn&& fn) {
  fn(&el->first);
  fn(&el->second);
  return detail::overload_tag(el);
}

template <typename Ctx, typename A, typename B, typename Fn>
detail::cista_overload<std::pair<A, B>> recurse(Ctx&, std::pair<A, B>* el,
                                                Fn&& fn) {
  fn(&el->first);
  fn(&el->second);
  return detail::overload_tag(el);
}

// --- OFFSET_PTR<T> ---
template <typename Ctx, typename T>
detail::cista_overload<offset_ptr<T>> convert_endian_and_ptr(
    Ctx const& c, offset_ptr<T>* el) {
  c.convert_endian(el->offset_);
  return detail::overload_tag(el);
}

template <typename Ctx, typename T>
detail::cista_overload<offset_ptr<T>> check_state(Ctx const& c,
                                                  offset_ptr<T>* el) {
  c.check_ptr(*el);
  return detail::overload_tag(el);
}

template <typename Ctx, typename T, typename Fn>
detail::cista_overload<offset_ptr<T>> recurse(Ctx& c, offset_ptr<T>* el,
                                              Fn&& fn) {
  if constexpr (is_mode_enabled(Ctx::MODE,
                                mode::DEEP_CHECK | mode::_PHASE_II)) {
    CISTA_UNUSED_PARAM(fn)
    follow_ptr(c, static_cast<T*>(*el));
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
    CISTA_UNUSED_PARAM(fn)
  }
  return detail::overload_tag(el);
}

// --- VECTOR<T> ---
namespace detail {
template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType, typename Object>
void convert_own_fields(Ctx const& c,
                        basic_vector<T, Ptr, Indexed, TemplateSizeType>* el,
                        Object object) {
  detail::convert_own_ptr(c, &el->el_, object);
  c.convert_endian(el->allocated_size_);
  c.convert_endian(el->used_size_);
}
}  // namespace detail

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType>
detail::cista_overload<basic_vector<T, Ptr, Indexed, TemplateSizeType>>
convert_endian_and_ptr(Ctx const& c,
                       basic_vector<T, Ptr, Indexed, TemplateSizeType>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::overload_tag(el);
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType>
detail::cista_overload<basic_vector<T, Ptr, Indexed, TemplateSizeType>>
check_state(Ctx const& c, basic_vector<T, Ptr, Indexed, TemplateSizeType>* el) {
  auto const size = checked_multiplication(
      static_cast<std::size_t>(el->allocated_size_), sizeof(T));
  c.check_ptr(el->el_, size);
  c.claim(size);
  c.check_bool(el->self_allocated_);
  c.require(!el->self_allocated_, "vec self-allocated");
  c.require(el->allocated_size_ == el->used_size_, "vec size mismatch");
  c.require((el->size() == 0U) == (el->el_ == nullptr), "vec size=0 <=> ptr=0");
  return detail::overload_tag(el);
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType, typename Fn>
detail::cista_overload<basic_vector<T, Ptr, Indexed, TemplateSizeType>> recurse(
    Ctx&, basic_vector<T, Ptr, Indexed, TemplateSizeType>* el, Fn&& fn) {
  for (auto& m : *el) {  // NOLINT(clang-analyzer-core.NullDereference)
    fn(&m);
  }
  return detail::overload_tag(el);
}

// --- CSTRING ---
namespace detail {
template <typename Ctx, typename Ptr, typename Object>
void convert_own_fields(Ctx const& c, generic_cstring<Ptr>* el, Object object) {
  if (!el->is_short()) {
    detail::convert_own_ptr(c, &el->h_.ptr_, object);
    c.convert_endian(el->h_.size_);
  }
}
}  // namespace detail

template <typename Ctx, typename Ptr>
detail::cista_overload<generic_cstring<Ptr>> convert_endian_and_ptr(
    Ctx const& c, generic_cstring<Ptr>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<generic_cstring<Ptr>> check_state(
    Ctx const& c, generic_cstring<Ptr>* el) {
  if (!el->is_short()) {
    c.require(el->h_.ptr_ != nullptr, "cstring: heap mode needs data");
    // The serializer writes the characters and a terminating zero.
    auto const size = checked_addition(static_cast<std::size_t>(el->h_.size_),
                                       std::size_t{1U});
    c.check_ptr(el->h_.ptr_, size);
    c.claim(size);
    c.check_bool(el->h_.self_allocated_);
    c.require(!el->h_.self_allocated_, "cstring self-allocated");
  } else {
    c.require(el->size() <= generic_cstring<Ptr>::short_length_limit,
              "cstring short length");
  }
  c.require(el->data()[el->size()] == '\0', "cstring terminator");
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_cstring<Ptr>> convert_endian_and_ptr(
    Ctx const& c, basic_cstring<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_cstring<Ptr>*>(el));
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_cstring<Ptr>> check_state(Ctx const& c,
                                                       basic_cstring<Ptr>* el) {
  check_state(c, static_cast<generic_cstring<Ptr>*>(el));
  return detail::overload_tag(el);
}

// --- STRING ---
namespace detail {
template <typename Ctx, typename Ptr, typename Object>
void convert_own_fields(Ctx const& c, generic_string<Ptr>* el, Object object) {
  if (*reinterpret_cast<std::uint8_t const*>(&el->s_.is_short_) == 0U) {
    detail::convert_own_ptr(c, &el->h_.ptr_, object);
    c.convert_endian(el->h_.size_);
  }
}
}  // namespace detail

template <typename Ctx, typename Ptr>
detail::cista_overload<generic_string<Ptr>> convert_endian_and_ptr(
    Ctx const& c, generic_string<Ptr>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<generic_string<Ptr>> check_state(
    Ctx const& c, generic_string<Ptr>* el) {
  c.check_bool(el->s_.is_short_);
  if (!el->is_short()) {
    auto const size =
        checked_multiplication(static_cast<std::size_t>(el->h_.size_),
                               sizeof(typename generic_string<Ptr>::CharT));
    c.check_ptr(el->h_.ptr_, size);
    c.claim(size);
    c.check_bool(el->h_.self_allocated_);
    c.require(!el->h_.self_allocated_, "string self-allocated");
    c.require((el->h_.size_ == 0) == (el->h_.ptr_ == nullptr),
              "str size=0 <=> ptr=0");
  }
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr, typename Fn>
detail::cista_overload<generic_string<Ptr>> recurse(Ctx&,
                                                    generic_string<Ptr>* el,
                                                    Fn&& fn) {
  using Type = generic_string<Ptr>;
  if constexpr (sizeof(typename Type::CharT) > 1) {
    typename Type::CharT* s = el->data();
    std::size_t const size = static_cast<std::size_t>(el->size());
    for (std::size_t i = 0; i < size; ++i) {
      fn(&s[i]);
    }
  }
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_string<Ptr>> convert_endian_and_ptr(
    Ctx const& c, basic_string<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_string<Ptr>*>(el));
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_string<Ptr>> check_state(Ctx const& c,
                                                      basic_string<Ptr>* el) {
  check_state(c, static_cast<generic_string<Ptr>*>(el));
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr, typename Fn>
detail::cista_overload<basic_string<Ptr>> recurse(Ctx& c, basic_string<Ptr>* el,
                                                  Fn&& fn) {
  recurse(c, static_cast<generic_string<Ptr>*>(el), fn);
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_string_view<Ptr>> convert_endian_and_ptr(
    Ctx const& c, basic_string_view<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_string<Ptr>*>(el));
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr>
detail::cista_overload<basic_string_view<Ptr>> check_state(
    Ctx const& c, basic_string_view<Ptr>* el) {
  check_state(c, static_cast<generic_string<Ptr>*>(el));
  return detail::overload_tag(el);
}

template <typename Ctx, typename Ptr, typename Fn>
detail::cista_overload<basic_string_view<Ptr>> recurse(
    Ctx& c, basic_string_view<Ptr>* el, Fn&& fn) {
  recurse(c, static_cast<generic_string<Ptr>*>(el), fn);
  return detail::overload_tag(el);
}

// --- UNIQUE_PTR<T> ---
namespace detail {
template <typename Ctx, typename T, typename Ptr, typename Object>
void convert_own_fields(Ctx const& c, basic_unique_ptr<T, Ptr>* el,
                        Object object) {
  detail::convert_own_ptr(c, &el->el_, object);
}
}  // namespace detail

template <typename Ctx, typename T, typename Ptr>
detail::cista_overload<basic_unique_ptr<T, Ptr>> convert_endian_and_ptr(
    Ctx const& c, basic_unique_ptr<T, Ptr>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::overload_tag(el);
}

template <typename Ctx, typename T, typename Ptr>
detail::cista_overload<basic_unique_ptr<T, Ptr>> check_state(
    Ctx const& c, basic_unique_ptr<T, Ptr>* el) {
  c.check_ptr(el->el_);
  c.check_bool(el->self_allocated_);
  c.require(!el->self_allocated_, "unique_ptr self-allocated");
  c.claim(el->el_ == nullptr ? 0U : sizeof(T));
  return detail::overload_tag(el);
}

template <typename Ctx, typename T, typename Ptr, typename Fn>
detail::cista_overload<basic_unique_ptr<T, Ptr>> recurse(
    Ctx&, basic_unique_ptr<T, Ptr>* el, Fn&& fn) {
  if (el->el_ != nullptr) {
    fn(static_cast<T*>(el->el_));
  }
  return detail::overload_tag(el);
}

// --- MUTABLE_FWS_MULTIMAP<T> ---
template <typename Ctx, typename T, typename SizeType,
          template <typename> typename Vec, std::size_t Log2MaxEntriesPerBucket,
          typename Fn>
detail::cista_overload<
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>>
recurse(
    Ctx&,
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>* el,
    Fn&& fn) {
  fn(&el->index_);
  fn(&el->data_);
  fn(&el->free_buckets_);
  fn(&el->element_count_);
  return detail::overload_tag(el);
}

// --- HASH_STORAGE<T> ---
namespace detail {
template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq,
          typename Object>
void convert_own_fields(Ctx const& c,
                        hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el,
                        Object object) {
  detail::convert_own_ptr(c, &el->entries_, object);
  detail::convert_own_ptr(c, &el->ctrl_, object);
  c.convert_endian(el->size_);
  c.convert_endian(el->capacity_);
  c.convert_endian(el->growth_left_);
}
}  // namespace detail

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
detail::cista_overload<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
convert_endian_and_ptr(Ctx const& c,
                       hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el) {
  convert_own_fields(c, el, detail::object_unchecked{});
  return detail::overload_tag(el);
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
detail::cista_overload<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
check_state(Ctx const& c,
            hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el) {
  using Type = decay_t<remove_pointer_t<decltype(el)>>;
  c.require(el->ctrl_ != nullptr, "hash storage: ctrl must be set");

  // The capacity has 64 bits on every platform. Do not let it wrap around to
  // a small one where std::size_t has 32 bits.
  auto const capacity = static_cast<std::size_t>(el->capacity_);
  c.require(capacity == el->capacity_, "hash storage: capacity out of bounds");
  c.require((el->capacity_ & (el->capacity_ + 1U)) == 0U,
            "hash storage: capacity must be 2^n-1");
  auto const entries_size = checked_multiplication(capacity, sizeof(T));
  auto const ctrl_size =
      checked_addition(capacity, 1U, static_cast<std::size_t>(Type::WIDTH));
  auto const size = checked_addition(entries_size, ctrl_size);
  c.check_ptr(el->entries_, size);
  c.claim(size);
  c.check_ptr(el->ctrl_, ctrl_size);
  c.require(
      el->entries_ == nullptr ||
          reinterpret_cast<std::uint8_t const*>(ptr_cast(el->ctrl_)) ==
              reinterpret_cast<std::uint8_t const*>(ptr_cast(el->entries_)) +
                  entries_size,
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
  for (auto i = st_t{0U}; i != Type::WIDTH; ++i) {
    c.require(el->ctrl_[el->capacity_ + 1U + i] ==
                  (i < el->capacity_ ? el->ctrl_[i] : Type::EMPTY),
              "hash storage: cloned ctrl bytes");
  }

  auto [total_empty, total_full, total_deleted] = std::accumulate(
      ptr_cast(el->ctrl_), ptr_cast(el->ctrl_) + el->capacity_,
      std::tuple{st_t{0U}, st_t{0U}, st_t{0U}},
      [](std::tuple<st_t, st_t, st_t> const acc,
         typename Type::ctrl_t const& ctrl) {
        auto const [empty, full, deleted] = acc;
        return std::tuple{Type::is_empty(ctrl) ? empty + 1 : empty,
                          Type::is_full(ctrl) ? full + 1 : full,
                          Type::is_deleted(ctrl) ? deleted + 1 : deleted};
      });

  c.require(el->size_ == total_full, "hash storage: size");
  c.require(total_empty + total_full + total_deleted == el->capacity_,
            "hash storage: empty + full + deleted = capacity");

  // Full and deleted slots both count towards the maximum load.
  auto const max_load = Type::capacity_to_growth(el->capacity_);
  auto const load = total_full + total_deleted;
  c.require(load <= max_load && el->growth_left_ <= max_load - load,
            "hash storage: growth left");
  return detail::overload_tag(el);
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq,
          typename Fn>
detail::cista_overload<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
recurse(Ctx&, hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el, Fn&& fn) {
  // Not with the iterators of the table: they follow the control bytes, which
  // an entry of a crafted buffer could change.
  using Type = hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>;
  auto* const entries = ptr_cast(el->entries_);
  auto const* const ctrl = ptr_cast(el->ctrl_);
  auto const capacity = el->capacity_;
  for (auto i = typename Type::size_type{0U}; i != capacity; ++i) {
    if (Type::is_full(ctrl[i])) {
      fn(entries + i);
    }
  }
  return detail::overload_tag(el);
}

// --- BITVEC ---
template <typename Ctx, typename Vec, typename Key>
detail::cista_overload<basic_bitvec<Vec, Key>> convert_endian_and_ptr(
    Ctx const& c, basic_bitvec<Vec, Key>* el) {
  c.convert_endian(el->size_);
  return detail::overload_tag(el);
}

// --- BITSET<SIZE> ---
template <typename Ctx, std::size_t Size, typename Fn>
detail::cista_overload<bitset<Size>> recurse(Ctx&, bitset<Size>* el, Fn&& fn) {
  fn(&el->blocks_);
  return detail::overload_tag(el);
}

// --- ARRAY<T> ---
template <typename Ctx, typename T, std::size_t Size, typename Fn>
detail::cista_overload<array<T, Size>> recurse(Ctx&, array<T, Size>* el,
                                               Fn&& fn) {
  for (auto& m : *el) {
    fn(&m);
  }
  return detail::overload_tag(el);
}

// --- VARIANT<T...> ---
template <typename Ctx, typename... T>
detail::cista_overload<variant<T...>> convert_endian_and_ptr(
    Ctx const& c, variant<T...>* el) {
  c.convert_endian(el->idx_);
  return detail::overload_tag(el);
}

template <typename Ctx, typename Fn, typename... T>
detail::cista_overload<variant<T...>> recurse(Ctx&, variant<T...>* el,
                                              Fn&& fn) {
  el->apply([&](auto&& t) { fn(&t); });
  return detail::overload_tag(el);
}

template <typename Ctx, typename... T>
detail::cista_overload<variant<T...>> check_state(Ctx const& c,
                                                  variant<T...>* el) {
  c.require(el->index() < sizeof...(T), "variant index");
  return detail::overload_tag(el);
}

// --- OPTIONAL<T> ---
template <typename Ctx, typename T>
detail::cista_overload<optional<T>> check_state(Ctx const& c, optional<T>* el) {
  c.check_bool(el->valid_);
  return detail::overload_tag(el);
}

template <typename Ctx, typename Fn, typename T>
detail::cista_overload<optional<T>> recurse(Ctx&, optional<T>* el, Fn&& fn) {
  if (el->valid_) {
    fn(&(el->value()));
  }
  return detail::overload_tag(el);
}

// --- TUPLE<T...> ---
template <typename Ctx, typename Fn, typename... T>
detail::cista_overload<tuple<T...>> recurse(Ctx&, tuple<T...>* el, Fn&& fn) {
  cista::apply([&](auto&&... args) { (fn(&args), ...); }, *el);
  return detail::overload_tag(el);
}

// --- TIMEPOINT ---
template <typename Ctx, typename Clock, typename Dur>
detail::cista_overload<std::chrono::time_point<Clock, Dur>>
convert_endian_and_ptr(Ctx const& c, std::chrono::time_point<Clock, Dur>* el) {
  c.convert_endian(*reinterpret_cast<typename Dur::rep*>(el));
  return detail::overload_tag(el);
}

// --- DURATION ---
template <typename Ctx, typename Rep, typename Period>
detail::cista_overload<std::chrono::duration<Rep, Period>>
convert_endian_and_ptr(Ctx const& c, std::chrono::duration<Rep, Period>* el) {
  c.convert_endian(*reinterpret_cast<Rep*>(el));
  return detail::overload_tag(el);
}

namespace detail {

template <typename Ctx, typename Tasks>
void run_tasks(Ctx const& c, Tasks& tasks) {
  while (!tasks.empty()) {
    auto const t = tasks.back();
    tasks.pop_back();
    c.depth_ = 0U;
    t.fn_(&c, t.el_);
    if (&tasks != &c.tasks_) {
      run_tasks(c, c.tasks_);
    }
  }
}

template <typename Ctx, typename T>
void deserialize_all(Ctx const& c, T* el) {
  deserialize(c, el);
  if constexpr (is_mode_disabled(Ctx::MODE, mode::UNCHECKED)) {
    run_tasks(c, c.tasks_);
  }
  if constexpr (is_mode_enabled(Ctx::MODE,
                                mode::DEEP_CHECK | mode::_PHASE_II)) {
    c.is_following_ptrs_ = true;
    c.unclaimed_ = c.buffer_size();
    run_tasks(c, c.ptrs_);
  }
}

}  // namespace detail

template <typename T, mode const Mode = mode::NONE>
T* deserialize(std::uint8_t* from, std::uint8_t* to = nullptr) {
  if constexpr (is_mode_enabled(Mode, mode::CAST)) {
    CISTA_UNUSED_PARAM(to)
    return reinterpret_cast<T*>(from);
  } else {
    check<T, Mode>(from, to);
    auto const el = reinterpret_cast<T*>(from + data_start(Mode));

    deserialization_context<Mode> c{from, to};
    c.check_ptr(el);
    detail::deserialize_all(c, el);

    // Also without DEEP_CHECK if the first pass has converted something: that
    // can change what it has already checked.
    if constexpr (is_mode_enabled(Mode, mode::DEEP_CHECK) ||
                  is_mode_disabled(Mode, mode::UNCHECKED)) {
      using deep_context = deep_check_context<Mode | mode::_PHASE_II>;
      if constexpr (detail::needs_second_pass_v<deep_context, decay_t<T>>) {
        if (is_mode_enabled(Mode, mode::DEEP_CHECK) || c.is_modified_) {
          deep_context c1{from, to};
          detail::deserialize_all(c1, el);
        }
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
