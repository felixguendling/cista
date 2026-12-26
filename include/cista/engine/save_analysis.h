#pragma once

// What serialize() may leave out for a type, decided at compile time.
// Without reflection every question gets the answer that is always safe.

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "cista/engine/byte_range.h"
#include "cista/engine/container_model.h"
#include "cista/indexed.h"
#include "cista/mode.h"
#include "cista/offset_t.h"
#include "cista/reflection/backend.h"
#include "cista/reflection/for_each_field.h"

#if CISTA_HAS_REFLECTION
#include "cista/reflection/type_model.h"
#endif

namespace cista::detail {

template <typename Ctx>
inline constexpr bool zero_padding_v =
    is_mode_enabled(Ctx::MODE, mode::ZERO_PADDING);

// CISTA_PORTABLE: a type that the C++26 backends accept but
// the C++17 backend does not (a superset or extension type) is a compile
// error, for code that must also build as C++17. Without CISTA_PORTABLE,
// and in the C++17 backend itself, everything passes.
template <typename T>
constexpr bool legacy_accepts() {
#if defined(CISTA_PORTABLE) && (CISTA_HAS_REFLECTION || CISTA_HAS_BINDING_PACKS)
  if constexpr (has_cista_members_v<T>) {
    return true;
  } else if constexpr (is_extension_type_v<T> || !std::is_aggregate_v<T> ||
                       !std::is_standard_layout_v<T> ||
                       std::is_polymorphic_v<T> || std::is_union_v<T>) {
    return false;
  } else {
    // arity() counts initialisers: a base counts as one, a C array as many.
    constexpr auto const n =
        std::tuple_size_v<decltype(::cista::to_tuple(std::declval<T&>()))>;
    return n <= 128U && arity<T>() == n;
  }
#else
  return true;
#endif
}

template <typename T>
inline constexpr bool portable_v = legacy_accepts<T>();

#if CISTA_HAS_REFLECTION

// The return type of the overload that serialize(c, el, pos) picks for a T.
// The call is found through the arguments (Ctx is a type of cista), so it does
// not matter which overloads have been declared before this line.
template <typename Ctx, typename T>
using serialize_result_t = decltype(serialize(
    std::declval<Ctx&>(), std::declval<T const*>(), offset_t{}));

template <typename Ctx, typename T>
inline constexpr bool is_generic_serialize_v =
    is_generic_result_v<serialize_result_t<Ctx, T>>;

// True if only Cista's own functions (generic or for a container) save a T.
template <typename Ctx, typename T>
inline constexpr bool is_known_serialize_v =
    is_cista_result_v<serialize_result_t<Ctx, T>>;

// True if one of Cista's container overloads saves a T.
template <typename Ctx, typename T>
inline constexpr bool is_container_serialize_v =
    is_known_serialize_v<Ctx, T> && !is_generic_serialize_v<Ctx, T>;

// ---- Verbatim when saving: the serialized bytes of T are exactly
// its in-memory bytes for this context, so the block copy of the parent is
// already its complete serialization.
template <typename Ctx, typename T>
consteval bool ser_verbatim();

template <typename Ctx, typename T>
inline constexpr bool ser_verbatim_v =
#if defined(CISTA_NO_VERBATIM)
    false;
#else
    ser_verbatim<Ctx, std::remove_cv_t<T>>();
#endif

template <typename Ctx, typename... Ts>
consteval bool all_ser_verbatim(type_list<Ts...>) {
  return (ser_verbatim_v<Ctx, Ts> && ...);
}

// Cista's own overloads that write nothing but what their parts write.
template <typename Ctx, typename T>
consteval bool ser_container_verbatim() {
  using model = container_model<T>;
  if constexpr (model::storage == storage_kind::object ||
                model::storage == storage_kind::tagged) {
    return all_words_verbatim<Ctx>(typename model::words{}) &&
           all_ser_verbatim<Ctx>(typename model::children{});
  } else {
    return false;
  }
}

// ZERO_PADDING: there are bytes to zero. (A separate function: in a single
// `if constexpr (a && b)` both operands are instantiated, and padding_v is not
// free.)
template <typename Ctx, typename T>
consteval bool ser_zero_padding_blocks() {
  if constexpr (zero_padding_v<Ctx> && std::is_class_v<T>) {
    return padding_v<T>.size() != 0U ||
           container_model<T>::storage == storage_kind::tagged ||
           has_bit_padding<T>();
  } else {
    return false;
  }
}

template <typename Ctx, typename T>
consteval bool ser_verbatim() {
  if constexpr (std::is_reference_v<T>) {
    return false;  // rejected with a message by the parent
  } else if constexpr (ser_zero_padding_blocks<Ctx, T>()) {
    return false;
  } else if constexpr (is_container_serialize_v<Ctx, T>) {
    return ser_container_verbatim<Ctx, T>();
  } else if constexpr (!is_generic_serialize_v<Ctx, T>) {
    return false;  // a user overload
  } else if constexpr (is_pointer_v<T>) {
    return false;
  } else if constexpr (is_indexed_v<T>) {
    // A pointer target: it must be recorded unless nothing can point to it.
    return !Ctx::TRACK_POINTERS && ser_verbatim_v<Ctx, typename T::value_type>;
  } else if constexpr (std::is_union_v<T>) {
    return true;
  } else if constexpr (std::is_array_v<T>) {
    return ser_verbatim_v<Ctx, std::remove_extent_t<T>>;
  } else if constexpr (std::is_scalar_v<T>) {
    // The generic code converts integers only (floats and enums are copied).
    return !std::numeric_limits<T>::is_integer || word_verbatim_v<Ctx, T>;
  } else if constexpr (is_reflected_aggregate_v<T>) {
    if constexpr (skipped_fields_v<T>.size() != 0U) {
      return false;  // bytes to zero
    } else if constexpr (!portable_v<T> ||
                         (bit_fields_v<T>.size() != 0U &&
                          endian_conversion_necessary<Ctx::MODE>())) {
      return false;  // not skipped, so that the static_asserts see it
    } else {
      auto r = true;
      template for (constexpr auto m : fields_v<T>) {
        r = r && ser_verbatim_v<Ctx, field_type_t<m>>;
      }
      return r;
    }
  } else if constexpr (is_cista_members_type_v<T>) {
    return all_ser_verbatim<Ctx>(cista_members_types_t<T>{});
  } else {
    return false;
  }
}

// ---- Search in the type graph: everything that is serialized with a T.

// How serialize() treats a type.
enum class node_kind : std::uint8_t {
  value,  // copied: numbers, enums, unions
  pointer,  // a non-owning pointer
  opaque,  // a user overload, a reference or an incomplete type
  nested,  // visits other types, see nested_types
  unknown  // there is no way to serialize it
};

// True if nested_types(^^T) lists what is serialized through a T.
template <typename T>
inline constexpr bool has_nested_types_v =
    has_container_model_v<T> || is_indexed_v<T> ||
    is_reflected_aggregate_v<T> || is_cista_members_type_v<T>;

// The types that serialize() visits for a t of the kind `nested`.
consteval std::vector<std::meta::info> nested_types(std::meta::info const t) {
  using namespace std::meta;
  if (is_array_type(t)) {
    return {remove_extent(t)};
  }
  if (meta_bool(^^has_container_model_v, t)) {
    return meta_type_list(^^container_children_t, t);
  }
  if (meta_bool(^^is_indexed_v, t)) {
    return {template_arguments_of(t)[0]};
  }
  if (meta_bool(^^is_cista_members_type_v, t)) {
    return meta_type_list(^^cista_members_types_t, t);
  }
  auto const scan = extract<type_scan>(substitute(^^type_scan_v, std::array{
                                                                     t}));
  auto r = std::vector<info>{};
  if (scan.n_children_ <= scan.children_.size()) {
    r.assign(
        scan.children_.begin(),
        scan.children_.begin() + static_cast<std::ptrdiff_t>(scan.n_children_));
  } else {
    for (auto const m : fields_of(t)) {
      r.push_back(type_of(m));
    }
  }
  return r;
}

struct type_search {
  consteval node_kind classify(std::meta::info const t) const {
    using namespace std::meta;
    if (is_scalar_type(t)) {
      return is_pointer_type(t) ? node_kind::pointer : node_kind::value;
    }
    if (is_array_type(t)) {
      return node_kind::nested;
    }
    if (is_reference_type(t) || !is_complete_type(t)) {
      return node_kind::opaque;
    }
    if (has_template_arguments(t) && template_of(t) == ^^offset_ptr) {
      return node_kind::pointer;
    }
    if (!meta_bool(is_known_, ctx_, t)) {
      return node_kind::opaque;
    }
    if (is_union_type(t)) {
      return node_kind::value;
    }
    return meta_bool(^^has_nested_types_v, t) ? node_kind::nested
                                              : node_kind::unknown;
  }

  // An aggregate that is only unknown because it does not have standard layout:
  // the member that is to blame makes a better answer than the aggregate.
  static consteval bool is_spoiled_by_member(node_kind const kind,
                                             std::meta::info const t) {
    return kind == node_kind::unknown && std::meta::is_aggregate_type(t) &&
           !std::meta::is_standard_layout_type(t);
  }

  // Depth first. Returns the types on the way from the first match (front) to
  // t (back), or nothing.
  consteval std::vector<std::meta::info> find(std::meta::info t) {
    t = std::meta::remove_cv(std::meta::dealias(t));
    if (std::ranges::contains(seen_, t)) {
      return {};  // already on the walk: cycles terminate
    }
    seen_.push_back(t);
    auto const kind = classify(t);
    if (kind == node_kind::nested || is_spoiled_by_member(kind, t)) {
      for (auto const child : nested_types(t)) {
        if (auto path = find(child); !path.empty()) {
          path.push_back(t);
          return path;
        }
      }
    }
    return matches_(kind) ? std::vector{t} : std::vector<std::meta::info>{};
  }

  // `is_known` names a variable template <Ctx, T>: true if only Cista's own
  // functions handle T in this context.
  std::meta::info is_known_;
  std::meta::info ctx_;
  bool (*matches_)(node_kind);
  std::vector<std::meta::info> seen_{};
};

// ---- Pointer reachability: can serializing T ever reach a
// non-owning pointer? If not, nobody ever reads the offsets_ and
// vector_ranges_ maps of the context, so filling them is compiled out.
consteval bool may_reach_raw_ptr(std::meta::info const is_known,
                                 std::meta::info const ctx,
                                 std::meta::info const t) {
  return !type_search{
      is_known, ctx,
      [](node_kind const k) {
        return k == node_kind::pointer || k == node_kind::opaque ||
               k == node_kind::unknown;
      }}.find(t)
              .empty();
}

template <typename Ctx, typename T>
inline constexpr bool may_reach_raw_ptr_v =
#if defined(CISTA_NO_PTR_ELISION)
    true;
#else
    may_reach_raw_ptr(^^is_known_serialize_v, ^^Ctx, ^^T);
#endif

// ---- Diagnostics: the member path to a type that cannot be
// serialized, for example `graph::edges[]::f`.

// The step from a type to one of its nested_types.
consteval std::string path_step(std::meta::info const parent,
                                std::meta::info const child) {
  using namespace std::meta;
  auto const is_child = [&](info const t) {
    return remove_cv(dealias(t)) == child;
  };
  auto const is_container = meta_bool(^^has_container_model_v, parent);
  if (!is_container && meta_bool(^^is_indexed_v, parent)) {
    return {};
  }
  if (!is_container && is_class_type(parent) &&
      !meta_bool(^^is_cista_members_type_v, parent)) {
    auto const fields = fields_of(parent);
    auto const name =
        field_name(*std::ranges::find_if(fields, is_child, std::meta::type_of));
    return "::" + std::string{name.empty() ? "<unnamed>" : name};
  }
  auto const types = nested_types(parent);
  if (types.size() == 1U && (is_container || is_array_type(parent))) {
    return "[]";
  }
  auto const i = static_cast<std::size_t>(
      std::ranges::find_if(types, is_child) - types.begin());
  if (has_template_arguments(parent) &&
      (template_of(parent) == ^^pair || template_of(parent) == ^^std::pair)) {
    return i == 0U ? "::first" : "::second";
  }
  return "<" + number_str(i) + ">";
}

// Empty, or the message for a T that contains a type without a serializer.
template <typename Ctx, typename T>
consteval std::string_view make_serializer_error() {
  auto const path = type_search{
      ^^is_known_serialize_v, ^^Ctx, [](node_kind const k) {
        return k == node_kind::unknown;
      }}.find(^^T);
  if (path.empty()) {
    return {};
  }
  auto s = "cista: " + qualified_name_str(path.back());
  for (auto i = path.size() - 1U; i != 0U; --i) {
    s += path_step(path[i], path[i - 1U]);
  }
  s += " (type " + qualified_name_str(path.front()) +
       ") has no serializer; implement cista_members() or serialize() for it, "
       "or mark it [[=cista::attr::reflect]]";
  return std::define_static_string(s);
}

template <typename Ctx, typename T>
inline constexpr std::string_view serializer_error_v =
    make_serializer_error<Ctx, T>();

#else  // without reflection: the answers that are always safe

template <typename Ctx, typename T>
inline constexpr bool ser_verbatim_v = false;

template <typename Ctx, typename T>
inline constexpr bool may_reach_raw_ptr_v = true;

#endif

// True if serializing a member of type T may write zeros into bytes that
// belong to other members (see protect_shared_bytes): padding, and in
// reflection builds the skipped members of extension types.
template <typename Ctx, typename T>
constexpr bool may_write_zeros() {
  if constexpr (!std::is_class_v<T>) {
    return false;
  } else if constexpr (zero_padding_v<Ctx>) {
    return true;
  } else {
#if CISTA_HAS_REFLECTION
    return !is_container_serialize_v<Ctx, T>;
#else
    return false;
#endif
  }
}

#if CISTA_HAS_REFLECTION
// Nested, so that has_shared_bytes_v is only computed where it matters.
template <typename Ctx, typename T, typename Member>
consteval bool needs_protection() {
  if constexpr (may_write_zeros<Ctx, Member>()) {
    return has_shared_bytes_v<T>;
  } else {
    return false;
  }
}
#endif

}  // namespace cista::detail
