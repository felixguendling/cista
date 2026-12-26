#pragma once

// What deserialize() may leave out for a type, decided at compile time.
// Without reflection every question gets the answer that is always safe.

#include <cstddef>
#include <limits>
#include <type_traits>
#include <utility>

#include "cista/engine/container_model.h"
#include "cista/engine/save_analysis.h"
#include "cista/indexed.h"
#include "cista/mode.h"
#include "cista/reflection/backend.h"
#include "cista/reflection/for_each_field.h"
#include "cista/reflection/schema.h"
#include "cista/strong.h"

namespace cista::detail {

// Stands for "the struct that the child is a member of".
using member_of_struct = char[1];

// Tags for convert_own_fields: is the container known to be in the buffer?
struct object_checked {};
struct object_unchecked {};

#if CISTA_HAS_REFLECTION

struct any_fn {
  template <typename U>
  void operator()(U*) const;
};

// The return types of the overloads that loading a T picks. Like
// serialize_result_t, the calls are found through their arguments.
template <typename Ctx, typename T>
using convert_result_t = decltype(convert_endian_and_ptr(
    std::declval<Ctx const&>(), std::declval<T*>()));
template <typename Ctx, typename T>
using check_state_result_t =
    decltype(check_state(std::declval<Ctx const&>(), std::declval<T*>()));
template <typename Ctx, typename T>
using deserialize_result_t =
    decltype(deserialize(std::declval<Ctx const&>(), std::declval<T*>()));
template <typename Ctx, typename T>
using recurse_result_t = decltype(recurse(
    std::declval<Ctx const&>(), std::declval<T*>(), std::declval<any_fn>()));

template <typename Ctx, typename T>
inline constexpr bool is_generic_recurse_v =
    is_generic_result_v<recurse_result_t<Ctx, T>>;

// All four overloadable entry points of loading must be the generic ones.
// If one of them were missed, a function of the user would be skipped.
template <typename Ctx, typename T>
inline constexpr bool is_generic_deserialize_v =
    is_generic_result_v<convert_result_t<Ctx, T>> &&
    is_generic_result_v<check_state_result_t<Ctx, T>> &&
    is_generic_result_v<deserialize_result_t<Ctx, T>> &&
    is_generic_recurse_v<Ctx, T>;

// True if only Cista's own functions (generic or for a container) load a T.
template <typename Ctx, typename T>
inline constexpr bool is_known_deserialize_v =
    is_cista_result_v<convert_result_t<Ctx, T>> &&
    is_cista_result_v<check_state_result_t<Ctx, T>> &&
    is_cista_result_v<deserialize_result_t<Ctx, T>> &&
    is_cista_result_v<recurse_result_t<Ctx, T>>;

template <typename Ctx, typename T>
consteval bool des_verbatim();

// Verbatim when loading: deserializing a T that lies inside an
// already checked parent needs no work: nothing to convert, nothing to check,
// nothing to visit.
template <typename Ctx, typename T>
inline constexpr bool des_verbatim_v =
#if defined(CISTA_NO_VERBATIM)
    false;
#else
    des_verbatim<Ctx, std::remove_cv_t<T>>();
#endif

template <typename Ctx, typename... Ts>
consteval bool all_des_verbatim(type_list<Ts...>) {
  return (des_verbatim_v<Ctx, Ts> && ...);
}

// Cista's own overloads that do nothing but visit their parts. Not the ones
// with a tag: loading has to check it.
template <typename Ctx, typename T>
consteval bool des_container_verbatim() {
  using model = container_model<T>;
  if constexpr (model::storage == storage_kind::object) {
    return all_words_verbatim<Ctx>(typename model::words{}) &&
           all_des_verbatim<Ctx>(typename model::children{});
  } else {
    return false;
  }
}

// True if Cista's own functions load T, and so check the memory of everything
// that its recurse visits. The target of a unique_ptr is not checked by the
// unique_ptr but by the hooks of its pointer member, which the user may have
// replaced.
template <typename Ctx, typename T>
inline constexpr bool checks_children_v = is_known_deserialize_v<Ctx, T>;
template <typename Ctx, typename T, typename Ptr>
inline constexpr bool checks_children_v<Ctx, basic_unique_ptr<T, Ptr>> =
    is_known_deserialize_v<Ctx, basic_unique_ptr<T, Ptr>> &&
    is_known_deserialize_v<Ctx, Ptr>;

template <typename Ctx, typename T>
inline constexpr bool has_user_load_hooks_v = !checks_children_v<Ctx, T>;

// True if the children of the container T need no visit: its own hooks have
// converted and checked everything else, including the memory of the children.
// A user overload of check_state may not check that memory: then every child is
// visited.
template <typename Ctx, typename T>
consteval bool des_skip_children() {
  using model = container_model<T>;
  if constexpr (model::storage == storage_kind::other) {
    return false;
  } else if constexpr (all_des_verbatim<Ctx>(typename model::children{})) {
    return checks_children_v<Ctx, T>;
  } else {
    return false;
  }
}

// [[=cista::attr::strict_enum]] / strict_flags: values are checked
// once, in the first pass.
template <typename Ctx>
inline constexpr bool checks_enums_v =
    is_mode_disabled(Ctx::MODE, mode::UNCHECKED) &&
    is_mode_disabled(Ctx::MODE, mode::_PHASE_II);

// The enum behind T: T itself or the value type of a strong<T, Tag>.
template <typename T>
struct enum_value {
  using type = T;
  static T const& get(T const& x) { return x; }
};
template <typename T, typename Tag>
struct enum_value<strong<T, Tag>> {
  using type = typename enum_value<T>::type;
  static type const& get(strong<T, Tag> const& x) {
    return enum_value<T>::get(x.v_);
  }
};

// The annotations on the enum type T (or strong<T, Tag>) ask for checks.
template <typename Ctx, typename T>
inline constexpr bool des_enum_type_checks_v =
    checks_enums_v<Ctx> &&
    enum_type_checks_v<typename enum_value<T>::type>.any();

template <typename Ctx, typename T>
consteval bool des_enum_member_checks() {
  if constexpr (checks_enums_v<Ctx>) {
    return has_enum_member_checks<T>();
  } else {
    return false;
  }
}

// A variable template, so that it is computed once per type.
template <typename Ctx, typename T>
inline constexpr bool des_enum_member_checks_v =
    des_enum_member_checks<Ctx, T>();

template <typename Ctx, typename T>
consteval bool des_verbatim() {
  if constexpr (std::is_reference_v<T>) {
    return false;  // rejected with a message by the parent
  } else if constexpr (!is_known_deserialize_v<Ctx, T>) {
    return false;  // a user overload
  } else if constexpr (!is_generic_deserialize_v<Ctx, T>) {
    return des_container_verbatim<Ctx, T>();
  } else if constexpr (des_enum_type_checks_v<Ctx, T>) {
    return false;
  } else if constexpr (is_indexed_v<T>) {
    return des_verbatim_v<Ctx, typename T::value_type>;
  } else if constexpr (std::is_pointer_v<T> || is_pointer_v<T>) {
    return false;
  } else if constexpr (std::is_array_v<T>) {
    return des_verbatim_v<Ctx, std::remove_extent_t<T>>;
  } else if constexpr (std::is_scalar_v<T>) {
    return !std::numeric_limits<T>::is_integer || word_verbatim_v<Ctx, T>;
  } else if constexpr (std::numeric_limits<T>::is_integer) {
    // Class types with a numeric_limits specialization (strong<int>) are
    // converted by the generic convert_endian_and_ptr.
    return word_verbatim_v<Ctx, T>;
  } else if constexpr (is_reflected_aggregate_v<T>) {
    if constexpr (des_enum_member_checks_v<Ctx, T>) {
      return false;
    } else if constexpr (bit_fields_v<T>.size() != 0U &&
                         endian_conversion_necessary<Ctx::MODE>()) {
      return false;  // not skipped, so that the static_assert sees it
    } else {
      auto r = true;
      template for (constexpr auto m : fields_v<T>) {
        r = r && des_verbatim_v<Ctx, field_type_t<m>>;
      }
      return r;
    }
  } else if constexpr (is_cista_members_type_v<T>) {
    return all_des_verbatim<Ctx>(cista_members_types_t<T>{});
  } else if constexpr (to_tuple_works_v<T>) {
    return false;
  } else {
    return true;  // the generic hooks do nothing for such a type
  }
}

// True if the check_ptr of T and Cista's check_state for T cover everything
// that T's recurse visits: members and elements lie in checked memory then,
// and need no bounds and alignment check of their own. A cista_members()
// function and user overloads could point anywhere.
template <typename Ctx, typename T>
consteval bool des_children_checked() {
#if defined(CISTA_NO_CHECK_ELISION)
  return false;
#else
  if constexpr (std::is_array_v<T>) {
    return true;
  } else if constexpr (has_cista_members_v<T>) {
    return false;
  } else {
    return checks_children_v<Ctx, T>;
  }
#endif
}

template <typename Ctx, typename T>
inline constexpr bool des_children_checked_v = des_children_checked<Ctx, T>();

// True if convert_endian_and_ptr for T is the one of a Cista container with
// pointer members, and *el has been checked: its members need no check then.
template <typename Ctx, typename T>
inline constexpr bool converts_own_fields_v =
    des_children_checked_v<Ctx, T> && requires(Ctx const& c, T* el) {
      convert_own_fields(c, el, object_checked{});
    };

// The second pass of DEEP_CHECK follows non-owning pointers. It has nothing
// to do if none is reachable and no user overload could do something else.
template <typename Ctx, typename T>
inline constexpr bool needs_second_pass_v =
#if defined(CISTA_NO_PTR_ELISION)
    true;
#else
    may_reach_raw_ptr(^^is_known_deserialize_v, ^^Ctx, ^^T);
#endif

#else

template <typename Ctx, typename T>
inline constexpr bool des_verbatim_v = false;

template <typename Ctx, typename T>
inline constexpr bool has_user_load_hooks_v = true;  // visit everything

template <typename Ctx, typename T>
constexpr bool des_skip_children() {
  return false;
}

template <typename Ctx, typename T>
inline constexpr bool des_children_checked_v = false;

template <typename Ctx, typename T>
inline constexpr bool converts_own_fields_v = false;

template <typename Ctx, typename T>
inline constexpr bool needs_second_pass_v = true;

#endif

}  // namespace cista::detail
