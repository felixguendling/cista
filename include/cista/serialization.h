#pragma once

#include <chrono>
#include <complex>
#include <cstring>
#include <algorithm>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <vector>

#include "cista/aligned_alloc.h"
#include "cista/buffer.h"
#include "cista/checksum.h"
#include "cista/cista_member_offset.h"
#include "cista/containers.h"
#include "cista/decay.h"
#include "cista/endian/conversion.h"
#include "cista/force_inline.h"
#include "cista/free_self_allocated.h"
#include "cista/hash.h"
#include "cista/mode.h"
#include "cista/offset_t.h"
#include "cista/reflection/for_each_field.h"
#include "cista/serialized_size.h"
#include "cista/strong.h"
#include "cista/targets/buf.h"
#include "cista/targets/file.h"
#include "cista/type_hash/static_type_hash.h"
#include "cista/type_hash/type_hash.h"
#include "cista/unused_param.h"
#include "cista/verify.h"

namespace cista {

namespace detail {
template <typename T>
inline char type_id{};

template <typename T>
inline constexpr auto const has_byte_order_v =
    sizeof(T) != 1U &&
    (std::numeric_limits<T>::is_integer || std::is_enum_v<T> ||
     ((std::is_floating_point_v<T> || is_strong_v<T>) && sizeof(T) <= 8U));

template <typename T>
constexpr bool needs_ptr_check() {
  if constexpr (std::is_pointer_v<T> || std::is_same_v<T, bool>) {
    return true;
  } else {
    return !std::is_scalar_v<T> && !is_strong_v<T> && !is_indexed_v<T> &&
           !to_tuple_works_v<T>;
  }
}

template <typename T>
struct can_contain_itself : std::false_type {};

template <typename T, template <typename> typename Ptr, bool Indexed,
          typename SizeType>
struct can_contain_itself<basic_vector<T, Ptr, Indexed, SizeType>>
    : std::bool_constant<!std::is_scalar_v<T>> {};

template <typename T, typename Ptr>
struct can_contain_itself<basic_unique_ptr<T, Ptr>>
    : std::bool_constant<!std::is_scalar_v<T>> {};

template <typename T, template <typename> typename Ptr, typename GetKey,
          typename GetValue, typename Hash, typename Eq>
struct can_contain_itself<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
    : std::true_type {};

template <typename T, typename = void>
struct has_consistency_check : std::false_type {};

template <typename T>
struct has_consistency_check<
    T, std::void_t<decltype(std::declval<T const&>().cista_is_consistent())>>
    : std::true_type {};
}  // namespace detail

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

template <typename Target, mode Mode>
struct serialization_context {
  static constexpr auto const MODE = Mode;

  explicit serialization_context(Target& t) : t_{t} {}

  static bool compare(std::pair<void const*, vector_range> const& a,
                      std::pair<void const*, vector_range> const& b) noexcept {
    return a.first < b.first;
  }

  CISTA_FORCE_INLINE offset_t write(void const* ptr, std::size_t const size,
                                    std::size_t const alignment = 0) {
    if constexpr (is_mode_enabled(Mode, mode::ZERO_PADDING) &&
                  std::is_same_v<Target, buf<buffer>>) {
      auto const end = t_.size();
      auto const start = t_.write(ptr, size, alignment);
      std::fill(t_.base() + end, t_.addr(start), std::uint8_t{0U});
      return start;
    } else {
      return t_.write(ptr, size, alignment);
    }
  }

  template <typename T>
  CISTA_FORCE_INLINE void write(offset_t const pos, T const& val) {
    t_.write(static_cast<std::size_t>(pos), val);
  }

  template <typename T>
  CISTA_FORCE_INLINE bool resolve_pointer(offset_ptr<T> const& ptr,
                                          offset_t const pos,
                                          bool const add_pending = true) {
    return resolve_pointer(ptr.get(), pos, add_pending);
  }

  template <typename Ptr>
  CISTA_FORCE_INLINE bool resolve_pointer(Ptr ptr, offset_t const pos,
                                          bool const add_pending = true) {
    if (std::is_same_v<decay_t<remove_pointer_t<Ptr>>, void> && add_pending) {
      write(pos, convert_endian<MODE>(NULLPTR_OFFSET));
      return true;
    }
    if (ptr == nullptr) {
      write(pos, convert_endian<MODE>(NULLPTR_OFFSET));
      return true;
    }
    if (add_pending) {
      pending_.emplace_back(pending_offset{ptr_cast(ptr), pos});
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
  std::vector<pending_offset> objects_;
  std::vector<pending_offset> pending_;
  Target& t_;
};

template <typename T, typename Ctx>
void write_zeros(Ctx& c, offset_t const pos) {
  if constexpr (is_mode_enabled(Ctx::MODE, mode::ZERO_PADDING)) {
    static constexpr auto const zeros = array<std::uint8_t, sizeof(T)>{};
    c.write(pos, zeros);
  }
}

template <typename Ctx, typename T, typename... Members>
CISTA_FORCE_INLINE void serialize_members(Ctx& c, T const* origin,
                                          offset_t const pos,
                                          Members const*... members) {
  write_zeros<T>(c, pos);
  [[maybe_unused]] auto const write =
      [&](auto const* member) CISTA_LAMBDA_INLINE {
        auto const member_pos = pos + offset_between(origin, member);
        if constexpr (is_mode_enabled(Ctx::MODE, mode::ZERO_PADDING) &&
                      !std::is_empty_v<decay_t<decltype(*member)>>) {
          c.write(member_pos, *member);
        }
        serialize(c, member, member_pos);
      };
  (write(members), ...);
}

template <typename Ctx, typename T>
CISTA_FORCE_INLINE void serialize(Ctx& c, T const* origin, offset_t const pos) {
  using Type = decay_t<T>;
  if constexpr (std::is_union_v<Type>) {
    static_assert(std::is_standard_layout_v<Type> &&
                  std::is_trivially_copyable_v<Type>);
  } else if constexpr (is_pointer_v<Type>) {
    c.resolve_pointer(*origin, pos);
  } else if constexpr (is_indexed_v<Type>) {
    c.objects_.emplace_back(pending_offset{origin, pos});
    serialize(c, static_cast<typename Type::value_type const*>(origin), pos);
  } else if constexpr (!std::is_scalar_v<Type>) {
    static_assert(to_tuple_works_v<Type>, "Please implement custom serializer");
    apply_members(*origin, [&](auto&&... members) CISTA_LAMBDA_INLINE {
      serialize_members(c, origin, pos, &members...);
    });
  } else if constexpr (detail::has_byte_order_v<Type> &&
                       endian_conversion_necessary<Ctx::MODE>()) {
    c.write(pos, convert_endian_bits<Ctx::MODE>(*origin));
  } else {
    CISTA_UNUSED_PARAM(origin)
    CISTA_UNUSED_PARAM(pos)
  }
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType>
void serialize(Ctx& c,
               basic_vector<T, Ptr, Indexed, TemplateSizeType> const* origin,
               offset_t const pos) {
  using Type = basic_vector<T, Ptr, Indexed, TemplateSizeType>;

  auto const size = serialized_size<T>() * origin->used_size_;
  auto const start = origin->empty()
                         ? NULLPTR_OFFSET
                         : c.write(static_cast<T const*>(origin->el_), size,
                                   std::alignment_of_v<T>);

  c.write(pos + cista_member_offset(Type, el_),
          convert_endian<Ctx::MODE>(
              start == NULLPTR_OFFSET
                  ? start
                  : start - cista_member_offset(Type, el_) - pos));
  c.write(pos + cista_member_offset(Type, allocated_size_),
          convert_endian<Ctx::MODE>(origin->used_size_));
  serialize(c, &origin->used_size_,
            pos + cista_member_offset(Type, used_size_));
  c.write(pos + cista_member_offset(Type, self_allocated_), false);

  if constexpr (Indexed) {
    if (origin->el_ != nullptr) {
      c.vector_ranges_.emplace(origin->el_, vector_range{start, size});
    }
  }

  auto el_pos = start;
  for (auto const& el : *origin) {
    serialize(c, &el, el_pos);
    el_pos += serialized_size<T>();
  }
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void serialize(Ctx& c, generic_string<Ptr> const* origin,
                                  offset_t const pos) {
  using Type = generic_string<Ptr>;
  auto str_convert_endian = [](Ctx& ctx, offset_t const start,
                               typename Type::CharT const* str,
                               offset_t const size) -> void {
    if constexpr (sizeof(typename Type::CharT) > 1 &&
                  endian_conversion_necessary<Ctx::MODE>()) {
      for (offset_t i = 0; i < size; ++i) {
        ctx.write(
            start + i * static_cast<offset_t>(sizeof(typename Type::CharT)),
            convert_endian<Ctx::MODE>(str[i]));
      }
    }
  };

  if (origin->is_short()) {
    str_convert_endian(c, pos + cista_member_offset(Type, s_.s_), origin->s_.s_,
                       static_cast<offset_t>(Type::short_length_limit));
    return;
  }

  auto const start =
      (origin->h_.ptr_ == nullptr || origin->empty())
          ? NULLPTR_OFFSET
          : c.write(origin->data(),
                    origin->size() * sizeof(typename Type::CharT),
                    std::alignment_of_v<typename Type::CharT>);
  if (start != NULLPTR_OFFSET) {
    str_convert_endian(c, start, origin->data(),
                       static_cast<offset_t>(origin->size()));
  }
  c.write(pos + cista_member_offset(Type, h_.ptr_),
          convert_endian<Ctx::MODE>(
              start == NULLPTR_OFFSET
                  ? start
                  : start - cista_member_offset(Type, h_.ptr_) - pos));
  serialize(c, &origin->h_.size_, pos + cista_member_offset(Type, h_.size_));
  c.write(pos + cista_member_offset(Type, h_.self_allocated_), false);
}

template <typename Ctx, typename T, typename SizeType,
          template <typename> typename Vec, std::size_t Log2MaxEntriesPerBucket>
void serialize(Ctx& c,
               dynamic_fws_multimap_base<T, SizeType, Vec,
                                         Log2MaxEntriesPerBucket> const* origin,
               offset_t const pos) {
  using Type =
      dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>;
  serialize(c, &origin->index_, pos + cista_member_offset(Type, index_));
  serialize(c, &origin->data_, pos + cista_member_offset(Type, data_));
  serialize(c, &origin->free_buckets_,
            pos + cista_member_offset(Type, free_buckets_));
  serialize(c, &origin->element_count_,
            pos + cista_member_offset(Type, element_count_));
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void serialize(Ctx& c, generic_cstring<Ptr> const* origin,
                                  offset_t const pos) {
  using Type = generic_cstring<Ptr>;

  if (origin->is_short()) {
    return;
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
  serialize(c, &origin->h_.size_, pos + cista_member_offset(Type, h_.size_));
  c.write(pos + cista_member_offset(Type, h_.self_allocated_), false);
  c.write(pos + cista_member_offset(Type, h_.minus_one_),
          static_cast<char>(-1));
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void serialize(Ctx& c, basic_string<Ptr> const* origin,
                                  offset_t const pos) {
  serialize(c, static_cast<generic_string<Ptr> const*>(origin), pos);
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void serialize(Ctx& c, basic_string_view<Ptr> const* origin,
                                  offset_t const pos) {
  serialize(c, static_cast<generic_string<Ptr> const*>(origin), pos);
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void serialize(Ctx& c, basic_cstring<Ptr> const* origin,
                                  offset_t const pos) {
  serialize(c, static_cast<generic_cstring<Ptr> const*>(origin), pos);
}

template <typename Ctx, typename T, typename Ptr>
void serialize(Ctx& c, basic_unique_ptr<T, Ptr> const* origin,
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
    c.objects_.emplace_back(pending_offset{ptr_cast(origin->el_), start});
    serialize(c, ptr_cast(origin->el_), start);
  }
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
void serialize(Ctx& c,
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

  serialize(c, &origin->size_, pos + cista_member_offset(Type, size_));
  serialize(c, &origin->capacity_, pos + cista_member_offset(Type, capacity_));
  serialize(c, &origin->growth_left_,
            pos + cista_member_offset(Type, growth_left_));

  if (origin->entries_ != nullptr) {
    auto i = 0u;
    for (auto it = start;
         it != start + static_cast<offset_t>(origin->capacity_ *
                                             serialized_size<T>());
         it += serialized_size<T>(), ++i) {
      if (Type::is_full(origin->ctrl_[i])) {
        serialize(c, static_cast<T*>(origin->entries_ + i), it);
      } else {
        write_zeros<T>(c, it);
      }
    }
  }
}

template <typename Ctx, typename Rep, typename Period>
void serialize(Ctx& c, std::chrono::duration<Rep, Period> const* origin,
               offset_t const pos) {
  static_assert(sizeof(origin->count() == sizeof(*origin)));
  if constexpr (endian_conversion_necessary<Ctx::MODE>()) {
    c.write(pos, convert_endian<Ctx::MODE>(origin->count()));
  }
}

template <typename Ctx, typename Clock, typename Dur>
void serialize(Ctx& c, std::chrono::time_point<Clock, Dur> const* origin,
               offset_t const pos) {
  static_assert(sizeof(origin->time_since_epoch().count()) == sizeof(*origin));
  if constexpr (endian_conversion_necessary<Ctx::MODE>()) {
    c.write(pos, convert_endian<Ctx::MODE>(origin->time_since_epoch().count()));
  }
}

template <typename Ctx, typename Vec, typename Key>
void serialize(Ctx& c, basic_bitvec<Vec, Key> const* origin,
               offset_t const pos) {
  serialize_members(c, origin, pos, &origin->size_, &origin->blocks_);
}

template <typename Ctx, typename T>
CISTA_FORCE_INLINE void serialize(Ctx& c, std::complex<T> const* origin,
                                  offset_t const pos) {
  static_assert(sizeof(std::complex<T>) == 2U * sizeof(T));
  auto const* const parts = reinterpret_cast<T const*>(origin);
  serialize(c, &parts[0], pos);
  serialize(c, &parts[1], pos + static_cast<offset_t>(sizeof(T)));
}

template <typename Ctx, std::size_t Size>
void serialize(Ctx& c, bitset<Size> const* origin, offset_t const pos) {
  serialize(c, &origin->blocks_, pos);
}

template <typename Ctx, typename T, std::size_t Size>
void serialize(Ctx& c, array<T, Size> const* origin, offset_t const pos) {
  auto const size =
      static_cast<offset_t>(serialized_size<T>() * origin->size());
  auto i = 0U;
  for (auto it = pos; it != pos + size; it += serialized_size<T>()) {
    serialize(c, &(*origin)[i++], it);
  }
}

template <typename Ctx, typename A, typename B>
void serialize(Ctx& c, pair<A, B> const* origin, offset_t const pos) {
  serialize_members(c, origin, pos, &origin->first, &origin->second);
}

template <typename Ctx, typename A, typename B>
void serialize(Ctx& c, std::pair<A, B> const* origin, offset_t const pos) {
  serialize_members(c, origin, pos, &origin->first, &origin->second);
}

template <typename Ctx, typename... T>
void serialize(Ctx& c, variant<T...> const* origin, offset_t const pos) {
  origin->apply(
      [&](auto&& t) { serialize_members(c, origin, pos, &origin->idx_, &t); });
}

template <typename Ctx, typename T>
void serialize(Ctx& c, optional<T> const* origin, offset_t const pos) {
  if (origin->valid_) {
    serialize_members(c, origin, pos, &origin->valid_, &origin->value());
  } else {
    serialize_members(c, origin, pos, &origin->valid_);
  }
}

template <typename Ctx, typename... T>
void serialize(Ctx& c, tuple<T...> const* origin,
               cista::offset_t const offset) {
  ::cista::apply(
      [&](auto&&... args) { serialize_members(c, origin, offset, &args...); },
      *origin);
}

template <typename Ctx, typename T, typename Tag>
void serialize(Ctx& c, strong<T, Tag> const* origin,
               cista::offset_t const offset) {
  serialize(c, &origin->v_, offset);
}

constexpr offset_t integrity_start(mode const m) noexcept {
  offset_t start = 0;
  if (is_mode_enabled(m, mode::_RUNTIME_VERSION) ||
      is_mode_enabled(m, mode::WITH_STATIC_VERSION) ||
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
  serialization_context<Target, Mode> c{t};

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

  auto integrity_offset = offset_t{0};
  if constexpr (is_mode_enabled(Mode, mode::WITH_INTEGRITY) ||
                is_mode_enabled(Mode, mode::SKIP_INTEGRITY)) {
    auto const h = hash_t{};
    integrity_offset = c.write(&h, sizeof(h));
  }

  serialize(c, &value,
            c.write(&value, serialized_size<T>(),
                    std::alignment_of_v<decay_t<decltype(value)>>));

  if (!c.pending_.empty()) {
    for (auto const& o : c.objects_) {
      c.offsets_.emplace(o.origin_ptr_, o.pos_);
    }
  }
  for (auto& p : c.pending_) {
    if (!c.resolve_pointer(p.origin_ptr_, p.pos_, false)) {
      c.write(p.pos_, convert_endian<Mode>(NULLPTR_OFFSET));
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
[[noreturn]] inline void throw_overflow() {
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

  CISTA_FORCE_INLINE void claim(std::size_t const size) const {
    verify(size <= unclaimed_, "owned memory exceeds buffer");
    unclaimed_ -= size;
  }

  template <typename T>
  CISTA_FORCE_INLINE void convert_endian(T& el) const {
    if constexpr (sizeof(T) != 1U && endian_conversion_necessary<MODE>()) {
      auto const converted = convert_endian_bits<MODE>(el);
      std::memcpy(static_cast<void*>(&el), &converted, sizeof(T));
    }
  }

  template <typename Ptr>
  CISTA_FORCE_INLINE void deserialize_ptr(Ptr** ptr) const {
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
    auto* const target = offset == NULLPTR_OFFSET
                             ? nullptr
                             : reinterpret_cast<Ptr*>(checked_addition(
                                   reinterpret_cast<offset_t>(ptr), offset));
    std::memcpy(static_cast<void*>(ptr), &target, sizeof(target));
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
  CISTA_FORCE_INLINE void check_ptr(
      offset_ptr<T> const& el, std::size_t const size = type_size<T>()) const {
    if (el != nullptr) {
      check_ptr(el.get(), size);
    }
  }

  template <typename T>
  CISTA_FORCE_INLINE void check_ptr(
      T* el, std::size_t const size = type_size<T>()) const {
    if constexpr ((MODE & mode::UNCHECKED) == mode::UNCHECKED) {
      return;
    }

    if (el == nullptr || to_ == 0U) {
      return;
    }

    auto const pos = reinterpret_cast<intptr_t>(el);
    verify(pos >= from_, "underflow");
    verify(
        size < static_cast<std::size_t>(std::numeric_limits<intptr_t>::max()),
        "size out of bounds");
    verify(static_cast<intptr_t>(size) <= to_ - pos, "overflow");

    if constexpr (!std::is_same_v<std::remove_const_t<T>, void>) {
      verify((pos & static_cast<intptr_t>(std::alignment_of<decay_t<T>>() -
                                          1U)) == 0U,
             "ptr alignment");
    }
  }

  static CISTA_FORCE_INLINE void check_bool(bool const& b) {
    auto const val = *reinterpret_cast<std::uint8_t const*>(&b);
    verify(val <= 1U, "valid bool");
  }

  CISTA_FORCE_INLINE void require(bool condition, char const* msg) const {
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

template <mode Mode>
struct deep_check_context : public deserialization_context<Mode> {
  using parent = deserialization_context<Mode>;

  using parent::parent;

  template <typename Key>
  bool add_checked(void const* v) const {
    return checked_.emplace(&detail::type_id<Key>, v).second;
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
  }

  if constexpr ((Mode & mode::WITH_INTEGRITY) == mode::WITH_INTEGRITY) {
    verify(convert_endian<Mode>(*reinterpret_cast<std::uint64_t const*>(
               from + integrity_start(Mode))) ==
               checksum(std::string_view{
                   reinterpret_cast<char const*>(from + data_start(Mode)),
                   static_cast<std::size_t>(to - from - data_start(Mode))}),
           "invalid checksum");
  }
}

// --- GENERIC ---
template <typename Ctx, typename T>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  if constexpr (std::is_pointer_v<Type>) {
    c.deserialize_ptr(el);
  } else if constexpr (detail::has_byte_order_v<Type>) {
    c.convert_endian(*el);
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
  }
}

template <typename Ctx, typename T>
CISTA_FORCE_INLINE void check_state(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  if constexpr (std::is_pointer_v<Type> && !std::is_same_v<Type, void*>) {
    c.check_ptr(*el);
  } else if constexpr (std::is_same_v<Type, bool>) {
    c.check_bool(*el);
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
  }
}

template <typename Ctx, typename T, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx& c, T* el, Fn&& fn) {
  using Type = decay_t<T>;
  if constexpr (is_indexed_v<Type>) {
    fn(static_cast<typename T::value_type*>(el));
  } else if constexpr (to_tuple_works_v<Type>) {
    for_each_ptr_field(*el, [&](auto& f) CISTA_LAMBDA_INLINE { fn(f); });
  } else if constexpr (is_mode_enabled(Ctx::MODE,
                                       mode::DEEP_CHECK | mode::_PHASE_II) &&
                       std::is_pointer_v<Type>) {
    CISTA_UNUSED_PARAM(fn)
    follow_ptr(c, *el);
  } else {
    static_assert(std::is_scalar_v<Type> || std::is_union_v<Type> ||
                      is_strong_v<Type> ||
                      !std::is_base_of_v<deserialization_context<Ctx::MODE>,
                                         std::remove_const_t<Ctx>>,
                  "Please implement custom deserializer");
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
    CISTA_UNUSED_PARAM(fn)
  }
}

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

template <typename Ctx, typename T>
CISTA_FORCE_INLINE void deserialize_members(Ctx const& c, T* el) {
  recurse(c, el,
          [&](auto* entry) CISTA_LAMBDA_INLINE { deserialize(c, entry); });
  if constexpr (detail::has_consistency_check<T>::value &&
                is_mode_disabled(Ctx::MODE, mode::UNCHECKED)) {
    if (is_mode_enabled(Ctx::MODE, mode::_PHASE_II) || !c.is_modified_) {
      c.require(el->cista_is_consistent(), "inconsistent container");
    }
  }
}

template <typename Ctx, typename T>
void deserialize_elements(Ctx const& c, T* el) {
  deserialize_members(c, el);
}

template <typename Ctx, typename T>
void deserialize_deferred(Ctx const& c, T* el) {
  if (is_mode_disabled(Ctx::MODE, mode::_PHASE_II) && c.is_modified_) {
    auto const unclaimed = c.unclaimed_;
    c.unclaimed_ = c.buffer_size();
    check_state(c, el);
    c.unclaimed_ = unclaimed;
  }
  deserialize_members(c, el);
}

template <typename Ctx, typename T>
CISTA_FORCE_INLINE void deserialize(Ctx const& c, T* el) {
  using Type = decay_t<T>;
  if constexpr (detail::needs_ptr_check<Type>()) {
    c.check_ptr(el);
  }
  if constexpr (detail::can_contain_itself<Type>::value &&
                is_mode_enabled(Ctx::MODE, mode::_PHASE_II)) {
    if (!c.enter(el)) {
      return;
    }
  }
  if constexpr (is_mode_disabled(Ctx::MODE, mode::_PHASE_II)) {
    convert_endian_and_ptr(c, el);
  }
  if constexpr (is_mode_disabled(Ctx::MODE, mode::UNCHECKED)) {
    check_state(c, el);
  }
  if constexpr (detail::can_contain_itself<Type>::value) {
    if constexpr (is_mode_disabled(Ctx::MODE, mode::UNCHECKED)) {
      if (c.depth_ == Ctx::kMaxDepth) {
        c.tasks_.push_back({[](void const* ctx, void* x) {
                              deserialize_deferred(
                                  *static_cast<Ctx const*>(ctx),
                                  static_cast<T*>(x));
                            },
                            const_cast<void*>(static_cast<void const*>(el))});
        return;
      }
    }
    ++c.depth_;
    deserialize_elements(c, el);
    --c.depth_;
  } else {
    deserialize_members(c, el);
  }
}

// --- PAIR<A,B> ---
template <typename Ctx, typename A, typename B, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, pair<A, B>* el, Fn&& fn) {
  fn(&el->first);
  fn(&el->second);
}

template <typename Ctx, typename A, typename B, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, std::pair<A, B>* el, Fn&& fn) {
  fn(&el->first);
  fn(&el->second);
}

// --- OFFSET_PTR<T> ---
template <typename Ctx, typename T>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               offset_ptr<T>* el) {
  c.convert_endian(el->offset_);
}

template <typename Ctx, typename T>
CISTA_FORCE_INLINE void check_state(Ctx const& c, offset_ptr<T>* el) {
  c.check_ptr(*el);
}

template <typename Ctx, typename T, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx& c, offset_ptr<T>* el, Fn&& fn) {
  if constexpr (is_mode_enabled(Ctx::MODE,
                                mode::DEEP_CHECK | mode::_PHASE_II)) {
    CISTA_UNUSED_PARAM(fn)
    follow_ptr(c, static_cast<T*>(*el));
  } else {
    CISTA_UNUSED_PARAM(c)
    CISTA_UNUSED_PARAM(el)
    CISTA_UNUSED_PARAM(fn)
  }
}

// --- VECTOR<T> ---
template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType>
CISTA_FORCE_INLINE void convert_endian_and_ptr(
    Ctx const& c, basic_vector<T, Ptr, Indexed, TemplateSizeType>* el) {
  convert_endian_and_ptr(c, &el->el_);
  c.convert_endian(el->allocated_size_);
  c.convert_endian(el->used_size_);
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType>
CISTA_FORCE_INLINE void check_state(
    Ctx const& c, basic_vector<T, Ptr, Indexed, TemplateSizeType>* el) {
  auto const size = checked_multiplication(
      static_cast<std::size_t>(el->allocated_size_), sizeof(T));
  c.check_ptr(el->el_, size);
  c.claim(size);
  c.check_bool(el->self_allocated_);
  c.require(!el->self_allocated_, "vec self-allocated");
  c.require(el->allocated_size_ == el->used_size_, "vec size mismatch");
  c.require((el->size() == 0U) == (el->el_ == nullptr), "vec size=0 <=> ptr=0");
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          bool Indexed, typename TemplateSizeType, typename Fn>
CISTA_FORCE_INLINE void recurse(
    Ctx&, basic_vector<T, Ptr, Indexed, TemplateSizeType>* el, Fn&& fn) {
  for (auto& m : *el) {  // NOLINT(clang-analyzer-core.NullDereference)
    fn(&m);
  }
}

// --- CSTRING ---
template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               generic_cstring<Ptr>* el) {
  if (!el->is_short()) {
    convert_endian_and_ptr(c, &el->h_.ptr_);
    c.convert_endian(el->h_.size_);
  }
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void check_state(Ctx const& c, generic_cstring<Ptr>* el) {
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
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               basic_cstring<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_cstring<Ptr>*>(el));
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void check_state(Ctx const& c, basic_cstring<Ptr>* el) {
  check_state(c, static_cast<generic_cstring<Ptr>*>(el));
}

template <typename Ctx, typename Ptr, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, generic_cstring<Ptr>*, Fn&&) {}

template <typename Ctx, typename Ptr, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, basic_cstring<Ptr>*, Fn&&) {}

// --- STRING ---
template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               generic_string<Ptr>* el) {
  if (*reinterpret_cast<std::uint8_t const*>(&el->s_.is_short_) == 0U) {
    convert_endian_and_ptr(c, &el->h_.ptr_);
    c.convert_endian(el->h_.size_);
  }
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void check_state(Ctx const& c, generic_string<Ptr>* el) {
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
}

template <typename Ctx, typename Ptr, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, generic_string<Ptr>* el, Fn&& fn) {
  using Type = generic_string<Ptr>;
  if constexpr (sizeof(typename Type::CharT) > 1) {
    typename Type::CharT* s = el->data();
    std::size_t const size = static_cast<std::size_t>(el->size());
    for (std::size_t i = 0; i < size; ++i) {
      fn(&s[i]);
    }
  }
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               basic_string<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_string<Ptr>*>(el));
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void check_state(Ctx const& c, basic_string<Ptr>* el) {
  check_state(c, static_cast<generic_string<Ptr>*>(el));
}

template <typename Ctx, typename Ptr, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx& c, basic_string<Ptr>* el, Fn&& fn) {
  recurse(c, static_cast<generic_string<Ptr>*>(el), fn);
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               basic_string_view<Ptr>* el) {
  convert_endian_and_ptr(c, static_cast<generic_string<Ptr>*>(el));
}

template <typename Ctx, typename Ptr>
CISTA_FORCE_INLINE void check_state(Ctx const& c, basic_string_view<Ptr>* el) {
  check_state(c, static_cast<generic_string<Ptr>*>(el));
}

template <typename Ctx, typename Ptr, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx& c, basic_string_view<Ptr>* el, Fn&& fn) {
  recurse(c, static_cast<generic_string<Ptr>*>(el), fn);
}

// --- UNIQUE_PTR<T> ---
template <typename Ctx, typename T, typename Ptr>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               basic_unique_ptr<T, Ptr>* el) {
  convert_endian_and_ptr(c, &el->el_);
}

template <typename Ctx, typename T, typename Ptr>
CISTA_FORCE_INLINE void check_state(Ctx const& c,
                                    basic_unique_ptr<T, Ptr>* el) {
  c.check_ptr(el->el_);
  c.check_bool(el->self_allocated_);
  c.require(!el->self_allocated_, "unique_ptr self-allocated");
  c.claim(el->el_ == nullptr ? 0U : sizeof(T));
}

template <typename Ctx, typename T, typename Ptr, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, basic_unique_ptr<T, Ptr>* el, Fn&& fn) {
  if (el->el_ != nullptr) {
    fn(static_cast<T*>(el->el_));
  }
}

// --- MUTABLE_FWS_MULTIMAP<T> ---
template <typename Ctx, typename T, typename SizeType,
          template <typename> typename Vec, std::size_t Log2MaxEntriesPerBucket,
          typename Fn>
CISTA_FORCE_INLINE void recurse(
    Ctx&,
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>* el,
    Fn&& fn) {
  fn(&el->index_);
  fn(&el->data_);
  fn(&el->free_buckets_);
  fn(&el->element_count_);
}

// --- HASH_STORAGE<T> ---
template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
CISTA_FORCE_INLINE void convert_endian_and_ptr(
    Ctx const& c, hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el) {
  convert_endian_and_ptr(c, &el->entries_);
  convert_endian_and_ptr(c, &el->ctrl_);
  c.convert_endian(el->size_);
  c.convert_endian(el->capacity_);
  c.convert_endian(el->growth_left_);
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq>
CISTA_FORCE_INLINE void check_state(
    Ctx const& c, hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el) {
  using Type = decay_t<remove_pointer_t<decltype(el)>>;
  c.require(el->ctrl_ != nullptr, "hash storage: ctrl must be set");
  c.require((el->capacity_ & (el->capacity_ + 1U)) == 0U,
            "hash storage: capacity must be 2^n-1");
  auto const size = checked_addition(
      checked_multiplication(el->capacity_,
                             static_cast<typename Type::size_type>(sizeof(T))),
      checked_addition(el->capacity_, 1U, Type::WIDTH));
  c.check_ptr(el->entries_, size);
  c.claim(size);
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
}

template <typename Ctx, typename T, template <typename> typename Ptr,
          typename GetKey, typename GetValue, typename Hash, typename Eq,
          typename Fn>
CISTA_FORCE_INLINE void recurse(
    Ctx&, hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>* el, Fn&& fn) {
  using Type = hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>;
  auto* const entries = ptr_cast(el->entries_);
  auto const* const ctrl = ptr_cast(el->ctrl_);
  auto const capacity = el->capacity_;
  for (auto i = typename Type::size_type{0U}; i != capacity; ++i) {
    if (Type::is_full(ctrl[i])) {
      fn(entries + i);
    }
  }
}

template <typename Ctx, typename Vec, typename Key>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               basic_bitvec<Vec, Key>* el) {
  c.convert_endian(el->size_);
}

// --- BITSET<SIZE> ---
template <typename Ctx, std::size_t Size, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, bitset<Size>* el, Fn&& fn) {
  fn(&el->blocks_);
}

// --- ARRAY<T> ---
template <typename Ctx, typename T, std::size_t Size, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, array<T, Size>* el, Fn&& fn) {
  for (auto& m : *el) {
    fn(&m);
  }
}

// --- VARIANT<T...> ---
template <typename Ctx, typename... T>
CISTA_FORCE_INLINE void convert_endian_and_ptr(Ctx const& c,
                                               variant<T...>* el) {
  c.convert_endian(el->idx_);
}

template <typename Ctx, typename Fn, typename... T>
CISTA_FORCE_INLINE void recurse(Ctx&, variant<T...>* el, Fn&& fn) {
  el->apply([&](auto&& t) { fn(&t); });
}

template <typename Ctx, typename... T>
CISTA_FORCE_INLINE void check_state(Ctx const& c, variant<T...>* el) {
  c.require(el->index() < sizeof...(T), "variant index");
}

// --- OPTIONAL<T> ---
template <typename Ctx, typename T>
CISTA_FORCE_INLINE void check_state(Ctx const& c, optional<T>* el) {
  c.check_bool(el->valid_);
}

template <typename Ctx, typename Fn, typename T>
CISTA_FORCE_INLINE void recurse(Ctx&, optional<T>* el, Fn&& fn) {
  if (el->valid_) {
    fn(&(el->value()));
  }
}

// --- TUPLE<T...> ---
template <typename Ctx, typename Fn, typename... T>
CISTA_FORCE_INLINE void recurse(Ctx&, tuple<T...>* el, Fn&& fn) {
  cista::apply([&](auto&&... args) { (fn(&args), ...); }, *el);
}

// --- TIMEPOINT ---
template <typename Ctx, typename Clock, typename Dur>
CISTA_FORCE_INLINE void convert_endian_and_ptr(
    Ctx const& c, std::chrono::time_point<Clock, Dur>* el) {
  c.convert_endian(*reinterpret_cast<typename Dur::rep*>(el));
}

template <typename Ctx, typename Clock, typename Dur, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, std::chrono::time_point<Clock, Dur>*,
                                Fn&&) {}

// --- DURATION ---
template <typename Ctx, typename Rep, typename Period>
CISTA_FORCE_INLINE void convert_endian_and_ptr(
    Ctx const& c, std::chrono::duration<Rep, Period>* el) {
  c.convert_endian(*reinterpret_cast<Rep*>(el));
}

// --- COMPLEX<T> ---
template <typename Ctx, typename T, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, std::complex<T>* el, Fn&& fn) {
  auto* const parts = reinterpret_cast<T*>(el);
  fn(&parts[0]);
  fn(&parts[1]);
}

template <typename Ctx, typename Rep, typename Period, typename Fn>
CISTA_FORCE_INLINE void recurse(Ctx&, std::chrono::duration<Rep, Period>*,
                                Fn&&) {}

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
    deserialize_all(c, el);

    if constexpr (is_mode_enabled(Mode, mode::DEEP_CHECK) ||
                  is_mode_disabled(Mode, mode::UNCHECKED)) {
      if (is_mode_enabled(Mode, mode::DEEP_CHECK) || c.is_modified_) {
        deep_check_context<Mode | mode::_PHASE_II> c1{from, to};
        deserialize_all(c1, el);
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
