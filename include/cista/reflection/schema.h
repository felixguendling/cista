#pragma once

// Reflection-only schema features:
//
//   schema_hash_v<T>            schema hash v2: qualified type names, member
//                               names, offsets, sizes, alignments, container
//                               tags and sizeof(offset_t). Written by
//                               mode::WITH_SCHEMA_HASH. The members of every
//                               user type are described (class templates,
//                               unions, cista_members() types and types with
//                               a custom serializer included); Cista's and
//                               the standard library's templates are
//                               described by their name and arguments.
//   layout_at_version_t<T, V>   the layout a version-V writer used: T without
//                               the members marked [[=cista::attr::since{N}]]
//                               with N > V (generated with define_aggregate).
//                               Skipped members, bit-fields and alignas keep
//                               their place.
//   migrate<T>(old)             copies members by name into a new T.
//   enum checks                 [[=cista::attr::strict_enum]] and
//                               [[=cista::attr::strict_flags]].
//
// Schema evolution is a research prototype: flat structs only,
// nested containers are not migrated.

#include "cista/reflection/backend.h"

#if CISTA_HAS_REFLECTION

#include <cstddef>
#include <cstdint>
#include <array>
#include <meta>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "cista/hash.h"
#include "cista/offset_t.h"
#include "cista/reflection/for_each_field.h"
#include "cista/reflection/type_model.h"

namespace cista {

// ---- schema evolution
// ---------------------------------------------------------

namespace detail {

consteval std::uint32_t since_of(std::meta::info const m) {
  if (std::meta::is_base(m)) {
    return 0U;
  }
  auto const a = std::meta::annotations_of_with_type(m, ^^attr::since);
  return a.empty() ? 0U : std::meta::extract<attr::since>(a[0]).version;
}

// The alignment that the members of t give it: more only with alignas on t.
consteval std::size_t member_alignment(std::meta::info const t) {
  auto a = std::size_t{1U};
  for (auto const m : all_fields_of(t)) {
    a = std::max(a, std::meta::is_bit_field(m)
                        ? std::meta::alignment_of(std::meta::type_of(m))
                        : std::meta::alignment_of(m));
  }
  return a;
}

// True if a member of t starts inside the extent of the class-type member m:
// only [[no_unique_address]] allows that.
consteval bool shares_its_bytes(std::meta::info const t,
                                std::meta::info const m) {
  return !std::meta::is_bit_field(m) &&
         std::meta::is_class_type(std::meta::type_of(m)) &&
         !shared_bytes_of(t, m).empty();
}

template <typename T, std::uint32_t V>
consteval std::vector<std::meta::info> versioned_specs() {
  auto r = std::vector<std::meta::info>{};
  for (auto const m : all_fields_of(^^T)) {
    if (std::meta::is_base(m)) {
      throw "layout_at_version: types with bases are not supported";
    }
    if (!std::meta::has_identifier(m)) {
      throw "layout_at_version: anonymous members are not supported";
    }
    if (since_of(m) > V) {
      continue;
    }
    // Skipped members and bit-fields are part of the layout, too.
    auto o =
        std::meta::data_member_options{.name = std::meta::identifier_of(m)};
    for (auto const a : std::meta::annotations_of(m)) {
      o.annotations.push_back(std::meta::constant_of(a));
    }
    if (std::meta::is_bit_field(m)) {
      o.bit_width = static_cast<int>(std::meta::bit_size_of(m));
    } else {
      auto a = std::meta::alignment_of(m);
      if (r.empty() && std::meta::alignment_of(^^T) > member_alignment(^^T)) {
        a = std::meta::alignment_of(^^T);  // alignas on the type itself
      }
      if (a > std::meta::alignment_of(std::meta::type_of(m))) {
        o.alignment = static_cast<int>(a);
      }
      o.no_unique_address = shares_its_bytes(^^T, m);
    }
    r.push_back(std::meta::data_member_spec(std::meta::type_of(m), o));
  }
  return r;
}

template <typename T, std::uint32_t V>
struct versioned_layout {
  struct type;
  consteval { std::meta::define_aggregate(^^type, versioned_specs<T, V>()); }
};

// Compares the generated layout with T, as far as both must agree: up to the
// first member that is newer than V. What define_aggregate cannot express
// (packed types, for example) is found here instead of being read wrongly.
template <typename T, std::uint32_t V>
consteval bool versioned_layout_matches() {
  constexpr auto const gen = ^^typename versioned_layout<T, V>::type;
  auto const old = all_fields_of(gen);
  auto i = std::size_t{0U};
  for (auto const m : all_fields_of(^^T)) {
    if (since_of(m) > V) {
      return true;
    }
    if (std::meta::offset_of(m) != std::meta::offset_of(old[i])) {
      return false;
    }
    ++i;
  }
  return std::meta::size_of(gen) == std::meta::size_of(^^T) &&
         std::meta::alignment_of(gen) == std::meta::alignment_of(^^T);
}

template <typename T, std::uint32_t V>
struct checked_versioned_layout {
  static_assert(versioned_layout_matches<T, V>(),
                "cista::layout_at_version_t: the layout of an older version "
                "of this type cannot be generated (is it packed?)");
  using type = typename versioned_layout<T, V>::type;
};

// Copies the members (or bit-fields) of `from` to the ones of the same name.
template <typename T, typename Old>
constexpr void migrate_members(T& to, Old const& from) {
  template for (constexpr auto m : fields_v<T>) {
    template for (constexpr auto o : fields_v<Old>) {
      if constexpr (std::meta::identifier_of(m) ==
                    std::meta::identifier_of(o)) {
        to.[:m:] = from.[:o:];
      }
    }
  }
  template for (constexpr auto m : bit_fields_v<T>) {
    template for (constexpr auto o : bit_fields_v<Old>) {
      if constexpr (std::meta::identifier_of(m) ==
                    std::meta::identifier_of(o)) {
        to.[:m:] = from.[:o:];
      }
    }
  }
}

}  // namespace detail

// The layout of T as a version-V writer saw it.
template <typename T, std::uint32_t V>
using layout_at_version_t =
    typename detail::checked_versioned_layout<T, V>::type;

// Builds a T from any struct with members of the same names: members that
// the old struct does not have are value-initialised.
template <typename T, typename Old>
T migrate(Old const& old) {
  auto r = T{};
  detail::migrate_members(r, old);
  return r;
}

// ---- schema hash v2
// -----------------------------------------------------------

namespace detail {

// The type name that goes into the schema: generated version layouts carry
// the name of the type they were made from.
consteval std::string schema_type_name(std::meta::info const t) {
  using namespace std::meta;
  if (is_versioned_layout(t)) {
    return qualified_name_str(
        std::meta::template_arguments_of(std::meta::parent_of(t))[0]);
  }
  return qualified_name_str(t);
}

// Templates of Cista and of the standard library are described by their name
// and arguments. Everything else is described by its members.
consteval bool is_library_type(std::meta::info r) {
  auto outermost = r;
  while (std::meta::has_parent(r)) {
    r = std::meta::parent_of(r);
    if (r == ^^::) {
      break;
    }
    outermost = r;
  }
  return outermost == ^^::cista || outermost == ^^::std;
}

consteval std::string schema_describe(std::meta::info t,
                                      std::vector<std::meta::info>& seen);

// {name@offset:type;...}. Anonymous members have an empty name.
consteval std::string schema_describe_members(
    std::vector<std::meta::info> const& members,
    std::vector<std::meta::info>& seen) {
  auto s = std::string{"{"};
  for (auto const m : members) {
    if (std::meta::is_base(m)) {
      s += "base";
    } else if (std::meta::has_identifier(m)) {
      s += std::string{std::meta::identifier_of(m)};
    }
    s += "@";
    if (std::meta::is_bit_field(m)) {
      s += number_str(std::meta::offset_of(m).bytes * 8U +
                      static_cast<std::size_t>(std::meta::offset_of(m).bits)) +
           "b:" + schema_describe(std::meta::type_of(m), seen) + "/" +
           number_str(std::meta::bit_size_of(m)) + "b;";
    } else {
      s += number_str(std::meta::offset_of(m).bytes) + ":" +
           schema_describe(std::meta::type_of(m), seen) + ";";
    }
  }
  return s + "}";
}

// Skipped members are not serialized: only the bits that they take matter.
consteval std::string schema_describe_skipped(std::meta::info const t) {
  auto s = std::string{};
  for (auto const m : skipped_fields_of(t)) {
    s += "skip@" + number_str(bit_offset_of(m)) + "b/" +
         number_str(bits_of(m)) + "b;";
  }
  return s;
}

// Every base and data member of t, serialized or not.
consteval std::vector<std::meta::info> all_members_of(std::meta::info const t) {
  auto r = std::vector<std::meta::info>{};
  if (std::meta::is_class_type(t)) {
    r = std::meta::bases_of(t, unchecked_access());
  }
  for (auto const m :
       std::meta::nonstatic_data_members_of(t, unchecked_access())) {
    r.push_back(m);
  }
  return r;
}

consteval std::string schema_describe(std::meta::info t,
                                      std::vector<std::meta::info>& seen) {
  using namespace std::meta;
  t = std::meta::remove_cv(std::meta::dealias(t));
  for (auto i = std::size_t{0U}; i != seen.size(); ++i) {
    if (seen[i] == t) {
      return "#" + number_str(i);  // back reference: cycles terminate
    }
  }
  seen.push_back(t);

  if (std::meta::is_reference_type(t)) {
    return "&" + schema_describe(std::meta::remove_reference(t), seen);
  }
  if (!std::meta::is_complete_type(t)) {
    return schema_type_name(t);  // void or a function type, for example
  }
  auto const layout = ":" + number_str(std::meta::size_of(t)) + "/" +
                      number_str(std::meta::alignment_of(t));

  if (std::meta::is_array_type(t)) {
    return schema_describe(std::meta::remove_extent(t), seen) + "[" +
           number_str(std::meta::extent(t)) + "]";
  }
  if (std::meta::is_pointer_type(t)) {
    return "*" + schema_describe(std::meta::remove_pointer(t), seen);
  }
  if (std::meta::is_enum_type(t)) {
    return "enum " + schema_type_name(t) + layout;
  }
  if (std::meta::is_scalar_type(t)) {
    return schema_type_name(t) + layout;
  }
  auto const is_template = std::meta::has_template_arguments(t);
  auto const library = is_library_type(t);
  if (std::meta::is_union_type(t) && !library) {
    return "union " + schema_type_name(t) + layout +
           schema_describe_members(all_members_of(t), seen);
  }
  if (std::meta::is_class_type(t)) {
    if (is_extension_type(t) || is_versioned_layout(t) ||
        (std::meta::is_aggregate_type(t) &&
         !meta_bool(^^has_cista_members_v, t) && !(library && is_template))) {
      // The serialized members, and where the skipped ones are.
      auto members = fields_of(t);
      for (auto const m : bit_fields_of(t)) {
        members.push_back(m);
      }
      return "struct " + schema_type_name(t) + layout +
             schema_describe_members(members, seen) +
             schema_describe_skipped(t);
    }
    if (!library) {
      // What is serialized is not visible from here (cista_members() or a
      // custom serializer): all members are described, and the list that
      // cista_members() returns.
      auto s = "class " + schema_type_name(t) + layout;
      if (meta_bool(^^has_cista_members_v, t)) {
        s += "(";
        for (auto const c : meta_type_list(^^cista_members_types_t, t)) {
          s += schema_describe(c, seen) + ",";
        }
        s += ")";
      }
      return s + schema_describe_members(all_members_of(t), seen);
    }
  }
  if (is_template) {
    // A container or another template: its name is its tag.
    auto const tmpl = std::meta::template_of(t);
    auto s =
        scope_prefix(tmpl) + std::string{std::meta::identifier_of(tmpl)} + "<";
    for (auto const a : std::meta::template_arguments_of(t)) {
      s += std::meta::is_type(a) ? schema_describe(a, seen)
                                 : std::string{std::meta::display_string_of(a)};
      s += ",";
    }
    return s + ">" + layout;
  }
  return schema_type_name(t) + layout;
}

// FNV-1a, independent of CISTA_HASH: the schema hash is the same in every
// configuration.
consteval hash_t schema_fnv(std::string_view const s) {
  auto h = std::uint64_t{14695981039346656037ULL};
  for (auto const c : s) {
    h = (h ^ static_cast<std::uint8_t>(c)) * 1099511628211ULL;
  }
  return h;
}

template <typename T>
consteval hash_t make_schema_hash() {
  auto seen = std::vector<std::meta::info>{};
  auto const s =
      schema_describe(^^T, seen) + "|offset_t:" + number_str(sizeof(offset_t));
  return schema_fnv(s);
}

template <typename T>
consteval std::string_view make_schema_string() {
  auto seen = std::vector<std::meta::info>{};
  return std::string_view{
      std::define_static_string(schema_describe(^^T, seen) +
                                "|offset_t:" + number_str(sizeof(offset_t)))};
}

}  // namespace detail

// Schema hash v2 of T. Unlike type_hash, it changes when a member is renamed
// or members of the same type are swapped.
template <typename T>
inline constexpr hash_t schema_hash_v =
    detail::make_schema_hash<std::remove_cv_t<T>>();

// The text the schema hash is computed from (for diagnostics).
template <typename T>
constexpr std::string_view schema_string() {
  return detail::make_schema_string<std::remove_cv_t<T>>();
}

// ---- enum checks
// ----------------------------------------------------------------

namespace detail {

// Which checks the values of an enum need on load. The annotation is either
// on the enum type (then every value is checked, wherever it is stored) or on
// a member (an enum, a C array of enums or an enum bit-field).
struct enum_checks {
  constexpr bool any() const { return values_ || flags_; }
  bool values_{false};  // strict_enum
  bool flags_{false};  // strict_flags
};

consteval enum_checks enum_checks_of(std::meta::info const r) {
  return {has_annotation(r, ^^attr::strict_enum_t),
          has_annotation(r, ^^attr::strict_flags_t)};
}

template <typename T>
consteval enum_checks make_enum_type_checks() {
  if constexpr (std::is_enum_v<T>) {
    return enum_checks_of(^^T);
  } else {
    return {};
  }
}

// The checks that the annotations on the enum type T ask for.
template <typename T>
inline constexpr enum_checks enum_type_checks_v = make_enum_type_checks<T>();

// The values of the enumerators of E (a std::array, not
// define_static_array: see static_array).
template <typename E>
consteval auto make_enum_values() {
  constexpr auto const n = std::meta::enumerators_of(^^E).size();
  auto const v = std::meta::enumerators_of(^^E);
  std::array<E, n> a{};
  if constexpr (n != 0U) {
    for (auto i = std::size_t{0U}; i != n; ++i) {
      a[i] = std::meta::extract<E>(v[i]);
    }
  }
  return a;
}

template <typename E>
inline constexpr auto enum_values_v = make_enum_values<E>();

template <typename E>
constexpr bool is_enumerator(E const e) {
  for (auto const x : enum_values_v<E>) {
    if (x == e) {
      return true;
    }
  }
  return false;
}

template <typename E>
constexpr bool has_only_flag_bits(E const e) {
  auto all = std::uint64_t{0U};
  for (auto const x : enum_values_v<E>) {
    all |= static_cast<std::uint64_t>(x);
  }
  return (static_cast<std::uint64_t>(e) & ~all) == 0U;
}

// The checks for member m (not a base): its own annotations. Most members are
// deserialized by a call for their type, which does the checks of the type.
// Nobody makes that call for a bit-field, and for a member that cista_members()
// leaves out (unlisted: m belongs to a type with cista_members(), which does
// not say which members it lists): there, the annotations of the enum type
// count as well.
consteval enum_checks enum_member_checks(std::meta::info const m,
                                         bool const unlisted = false) {
  using namespace std::meta;
  if (std::meta::is_base(m) ||
      !std::meta::is_enum_type(
          std::meta::remove_all_extents(std::meta::type_of(m)))) {
    return {};
  }
  auto r = enum_checks_of(m);
  if (std::meta::is_bit_field(m) || unlisted) {
    auto const t = enum_checks_of(std::meta::dealias(std::meta::remove_cv(
        std::meta::remove_all_extents(std::meta::type_of(m)))));
    r.values_ = r.values_ || t.values_;
    r.flags_ = r.flags_ || t.flags_;
  }
  return r;
}

// The data members of t and of its base classes.
consteval std::vector<std::meta::info> data_members_with_inherited(
    std::meta::info const t) {
  auto r = std::vector<std::meta::info>{};
  for (auto const b : std::meta::bases_of(t, unchecked_access())) {
    for (auto const m : data_members_with_inherited(std::meta::type_of(b))) {
      r.push_back(m);
    }
  }
  for (auto const m :
       std::meta::nonstatic_data_members_of(t, unchecked_access())) {
    r.push_back(m);
  }
  return r;
}

// The members of t that need a check beyond the ones of their type. What
// cista_members() returns does not say which members these are: all members of
// such a type are looked at, also the ones that it leaves out.
consteval std::vector<std::meta::info> checked_enum_members_of(
    std::meta::info const t) {
  auto members = std::vector<std::meta::info>{};
  auto const unlisted = meta_bool(^^has_cista_members_v, t);
  if (unlisted) {
    members = data_members_with_inherited(t);
  } else {
    members = fields_of(t);
    for (auto const m : bit_fields_of(t)) {
      members.push_back(m);
    }
  }
  std::erase_if(members, [&](std::meta::info const m) {
    return !enum_member_checks(m, unlisted).any();
  });
  return members;
}

template <typename T>
inline constexpr auto checked_enum_members_v =
    static_array<T, ^^checked_enum_members_of>();

template <typename T>
consteval bool has_enum_member_checks() {
  if constexpr (std::is_class_v<T> && has_cista_members_v<T>) {
    return checked_enum_members_v<T>.size() != 0U;
  } else if constexpr (reflect_members_v<T>) {
    if constexpr (type_scan_v<T>.has_enum_members_) {
      return checked_enum_members_v<T>.size() != 0U;
    }
  }
  return false;
}

// Empty, or what is wrong with an annotation on a member of T, a type with
// cista_members() (scan_member_error looks at the members of all other types).
consteval std::string find_cista_members_error(std::meta::info const t) {
  using namespace std::meta;
  for (auto const m : nonstatic_data_members_of(t, unchecked_access())) {
    if (annotations_of(m).empty()) {
      continue;
    }
    if (is_skipped_field(m)) {
      return "cista: member " + describe(m) + " of " + describe(t) +
             " is marked [[=cista::attr::skip]], which has no effect in a type "
             "with cista_members(); mark the type [[=cista::attr::reflect]] "
             "instead";
    }
    if (enum_checks_of(m).any() && !enum_member_checks(m).any()) {
      return scan_member_error(t, m, type_of(m), true);
    }
  }
  return {};
}

template <typename T>
inline constexpr auto cista_members_error_v =
    std::string_view{std::define_static_string(find_cista_members_error(^^T))};

// Checks one enum value, or every element of a C array of enums.
template <enum_checks Checks, typename Ctx, typename E>
void check_enum(Ctx const& c, E const& e) {
  if constexpr (std::is_array_v<E>) {
    for (auto const& x : e) {
      check_enum<Checks>(c, x);
    }
  } else {
    if constexpr (Checks.values_) {
      c.require(is_enumerator(e), "enum value");
    }
    if constexpr (Checks.flags_) {
      c.require(has_only_flag_bits(e), "enum flags");
    }
  }
}

}  // namespace detail

}  // namespace cista

#endif  // CISTA_HAS_REFLECTION
