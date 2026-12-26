#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "cista/containers.h"
#include "cista/decay.h"
#include "cista/hash.h"
#include "cista/indexed.h"
#include "cista/reflection/to_tuple.h"
#include "cista/type_hash/hashed_members.h"
#include "cista/type_hash/type_name.h"

// Type hashes during constant evaluation. GCC instantiates a constexpr function
// when it is called, Clang when it is named: only with GCC the evaluation can
// give up before a large type graph hits a compiler limit. (MSVC is untested.)
#if CISTA_HAS_CONSTEXPR_HASH && !defined(CISTA_NO_CT_TYPE_HASH) && \
    defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12
#define CISTA_HAS_CT_TYPE_HASH 1
#define CISTA_TYPE_HASH_CONSTEXPR constexpr
#else
#define CISTA_HAS_CT_TYPE_HASH 0
#define CISTA_TYPE_HASH_CONSTEXPR inline
#endif

namespace cista {

// The types on the way to the current one, numbered in the order of their first
// visit. An overload of type_hash for your own type has this signature:
//
//   cista::hash_t type_hash(my_type const&, cista::hash_t,
//                           cista::type_hash_map_t&);
//
// (An overload, not a specialization of cista::type_hash.)
using type_hash_map_t = std::map<hash_t, unsigned>;

namespace detail {

// What is combined with a type hash: a number, the hash of a text, or the hash
// of the canonical name of a type (and its size).
#if CISTA_HAS_CONSTEXPR_HASH
using hash_operand = hash_t;

// Compilers limit the number of evaluation steps of every constant: a long name
// is hashed in parts.
struct type_name_hash {
  static constexpr auto const kPartSize = std::size_t{4096U};

  constexpr type_name_hash next_part(std::string_view const name) const {
    auto h = h_;
    auto const end =
        canonical_type_name{name.data(), name.size()}.for_each_char(
            end_, end_ + kPartSize, [&](char const c) {
              h = hash_combine(h, static_cast<std::uint8_t>(c));
            });
    return {end, h};
  }

  std::size_t end_{0U};
  hash_t h_{BASE_HASH};
};

template <typename T,
          std::size_t Part = type_str<T>().size() / type_name_hash::kPartSize>
inline constexpr type_name_hash type_name_hash_v =
    type_name_hash_v<T, Part - 1U>.next_part(type_str<T>());

template <typename T>
inline constexpr type_name_hash type_name_hash_v<T, 0U> =
    type_name_hash{}.next_part(type_str<T>());

constexpr hash_operand hash_of_text(std::string_view const s) {
  return hash(s);
}

template <typename T>
constexpr hash_operand hash_of_name() {
  return type_name_hash_v<T>.h_;
}

template <typename T>
constexpr hash_operand hash_of_name_and_size() {
  return hash_combine(hash_of_name<decay_t<T>>(), sizeof(T));
}
#else
// The hash function does not work during constant evaluation: only what it is
// called with is a constant.
struct hash_operand {
  enum class kind : std::uint8_t { number, text, name, name_and_size };

  constexpr hash_operand(hash_t const number) : number_{number} {}
  constexpr hash_operand(kind const k, std::string_view const text,
                         std::size_t const size = 0U)
      : number_{size}, text_{text}, kind_{k} {}

  operator hash_t() const {
    switch (kind_) {
      case kind::number: break;
      case kind::text: return hash(text_);
      case kind::name: return hash(canonical_type_str(text_));
      case kind::name_and_size:
        return hash_combine(hash(canonical_type_str(text_)),
                            static_cast<std::size_t>(number_));
    }
    return number_;
  }

  hash_t number_;
  std::string_view text_;
  kind kind_{kind::number};
};

constexpr hash_operand hash_of_text(std::string_view const s) {
  return {hash_operand::kind::text, s};
}

template <typename T>
constexpr hash_operand hash_of_name() {
  return {hash_operand::kind::name, type_str<T>()};
}

template <typename T>
constexpr hash_operand hash_of_name_and_size() {
  return {hash_operand::kind::name_and_size, type_str<decay_t<T>>(), sizeof(T)};
}
#endif

}  // namespace detail

template <typename T>
constexpr hash_t type2str_hash() noexcept {
  return detail::hash_of_name_and_size<T>();
}

namespace detail {

// Return type of Cista's own type_hash function. It takes the map as a
// template parameter only so that the probes below do not select it.
template <typename Map>
using type_hash_result_t =
    std::enable_if_t<std::is_same_v<Map, type_hash_map_t>, hash_t>;

// Argument types of the probes that find user overloads of type_hash. They
// have to be types of their own.
struct type_hash_probe_map : type_hash_map_t {};
struct type_hash_by_value_probe_map : type_hash_map_t {};

struct any_type {
  template <typename T>
  any_type(T const&);
};

struct no_user_type_hash_tag {};

// Last parameter of Cista's own type_hash, never passed. The probes find
// overloads, but no explicit specializations: with this parameter, a
// `template <> hash_t type_hash<my_type>(...)` does not compile instead of
// being ignored (which would change the hash).
struct overload_type_hash_instead_of_specializing_it {};

}  // namespace detail

// Cista's own type_hash, for every type without a user overload.
template <typename T, typename Map>
detail::type_hash_result_t<Map> type_hash(
    T const&, hash_t, Map&,
    detail::overload_type_hash_instead_of_specializing_it = {}) noexcept;

// Never defined: only named in unevaluated probes. A call with a
// type_hash_probe_map is ambiguous between this function and a user overload
// for T (that overload binds the first argument better, this one the third),
// so it only resolves here when T has no user overload.
template <typename T>
detail::no_user_type_hash_tag type_hash(T const volatile&, hash_t,
                                        detail::type_hash_probe_map&) noexcept;

// The same for overloads that take T by value: those are not better than a
// reference, but better than the conversion to any_type.
detail::no_user_type_hash_tag type_hash(
    detail::any_type const&, hash_t,
    detail::type_hash_by_value_probe_map&) noexcept;

namespace detail {

template <typename T, typename Map, typename = void>
struct probe_finds_no_overload : std::false_type {};

template <typename T, typename Map>
struct probe_finds_no_overload<
    T, Map,
    std::enable_if_t<
        std::is_same_v<decltype(type_hash(std::declval<T const&>(), hash_t{},
                                          std::declval<Map&>())),
                       no_user_type_hash_tag>>> : std::true_type {};

// True if Cista's own function computes type_hash(T). (A type derived from a
// type with a by-value or by-reference user overload may be reported as false.
// That is safe: its hash is then computed at run time.)
template <typename T>
constexpr bool has_no_user_type_hash() {
  if constexpr (!probe_finds_no_overload<T, type_hash_probe_map>::value) {
    return false;
  } else if constexpr (std::is_class_v<T> || std::is_union_v<T> ||
                       std::is_enum_v<T>) {
    return probe_finds_no_overload<T, type_hash_by_value_probe_map>::value;
  } else {
    return true;
  }
}

template <typename T>
inline constexpr bool has_no_user_type_hash_v = has_no_user_type_hash<T>();

// =============================================================================
// What goes into the hash of a type, as data: a list of steps for every type.
// hash_type() below is the only code that reads them, during constant
// evaluation and at run time.
// -----------------------------------------------------------------------------

struct type_hash_steps;

struct type_hash_step {
  enum class kind : std::uint8_t {
    once,  // stop here if the type with this name and size was visited before
    append_hash,  // h = hash_combine(h, operand)
    append_size,  // the same with a std::size_t
    prepend,  // h = hash_combine(operand, h)
    type,  // the steps of a type, count times
    types,  // the steps of several types
    call  // h = call(instance, h, visited types)
  };
  using type_fn = type_hash_steps (*)();
  using call_fn = hash_t (*)(void const* instance, hash_t, type_hash_map_t&);

  constexpr type_hash_step(kind const k, hash_operand const x)
      : operand_{x}, kind_{k} {}
  constexpr type_hash_step(char const* const s)
      : operand_{hash_of_text(s)}, kind_{kind::append_hash} {}
  constexpr type_hash_step(type_fn const type, std::size_t const count = 1U)
      : type_{type}, count_{count}, kind_{kind::type} {}
  template <std::size_t N>
  constexpr type_hash_step(type_fn const (&types)[N])  // see steps_of_all
      : types_{types}, count_{N - 1U}, kind_{kind::types} {}
  constexpr type_hash_step(call_fn const call)
      : call_{call}, kind_{kind::call} {}

  union {
    hash_operand operand_;
    type_fn type_;
    type_fn const* types_;
    call_fn call_;
  };
  std::size_t count_{0U};  // repetitions of type_, or length of types_
  kind kind_;
};

struct type_hash_steps {
  template <std::size_t N>
  constexpr type_hash_steps(type_hash_step const (&steps)[N])
      : begin_{steps}, end_{steps + N} {}

  type_hash_step const* begin_;
  type_hash_step const* end_;
};

template <typename T>
CISTA_TYPE_HASH_CONSTEXPR type_hash_steps steps_of();

// The null pointer at the end is only there because an array cannot be empty.
// Nothing compares with it: with -fsanitize=undefined, GCC does not take the
// comparison of a function with nullptr for a constant expression.
//
// Lists are shared: many types have the same member types.
template <typename... T>
inline constexpr type_hash_step::type_fn steps_of_all[] = {steps_of<T>...,
                                                           nullptr};

template <typename T>
constexpr type_hash_step once() {
  return {type_hash_step::kind::once, hash_of_name_and_size<T>()};
}

template <typename T>
constexpr type_hash_step append_name_and_size() {
  return {type_hash_step::kind::append_hash, hash_of_name_and_size<T>()};
}

template <typename T>
constexpr type_hash_step prepend_name() {
  return {type_hash_step::kind::prepend, hash_of_name<T>()};
}

constexpr type_hash_step append(std::size_t const size) {
  return {type_hash_step::kind::append_size, size};
}

constexpr type_hash_step prepend(std::size_t const size) {
  return {type_hash_step::kind::prepend, size};
}

// The rule of a class template: false if T has none and is hashed by its
// structure.
template <typename T>
struct type_hash_rule : std::false_type {};

template <typename Rep, typename Period>
struct type_hash_rule<std::chrono::duration<Rep, Period>> : std::true_type {
  static constexpr type_hash_step steps[] = {"duration", steps_of<Rep>,
                                             prepend_name<Period>()};
};

template <typename Clock, typename Duration>
struct type_hash_rule<std::chrono::time_point<Clock, Duration>>
    : std::true_type {
  static constexpr type_hash_step steps[] = {"timepoint", steps_of<Duration>,
                                             prepend_name<Clock>()};
};

template <typename T, typename Tag>
struct type_hash_rule<strong<T, Tag>> : std::true_type {
  static constexpr type_hash_step steps[] = {"strong", steps_of<T>,
                                             prepend_name<Tag>()};
};

template <typename T, std::size_t Size>
struct type_hash_rule<array<T, Size>> : std::true_type {
  static constexpr type_hash_step steps[] = {"array", append(Size),
                                             steps_of<T>};
};

template <typename A, typename B>
struct type_hash_rule<pair<A, B>> : std::true_type {
  static constexpr type_hash_step steps[] = {steps_of<A>, steps_of<B>, "pair"};
};

template <typename A, typename B>
struct type_hash_rule<std::pair<A, B>> : type_hash_rule<pair<A, B>> {};

template <typename... T>
struct type_hash_rule<tuple<T...>> : std::true_type {
  static constexpr type_hash_step steps[] = {"tuple", steps_of_all<T...>};
};

template <typename... T>
struct type_hash_rule<variant<T...>> : std::true_type {
  static constexpr type_hash_step steps[] = {"variant", steps_of_all<T...>};
};

template <typename T>
struct type_hash_rule<optional<T>> : std::true_type {
  static constexpr type_hash_step steps[] = {"optional", steps_of<T>};
};

template <typename T>
struct type_hash_rule<indexed<T>> : std::true_type {
  static constexpr type_hash_step steps[] = {steps_of<T>};
};

template <typename T, template <typename> typename Ptr, bool Indexed,
          typename SizeType>
struct type_hash_rule<basic_vector<T, Ptr, Indexed, SizeType>>
    : std::true_type {
  static constexpr type_hash_step steps[] = {"vector", steps_of<T>};
};

template <typename T, typename Ptr>
struct type_hash_rule<basic_unique_ptr<T, Ptr>> : std::true_type {
  static constexpr type_hash_step steps[] = {"unique_ptr", steps_of<T>};
};

template <typename T, template <typename> typename Ptr, typename GetKey,
          typename GetValue, typename Hash, typename Eq>
struct type_hash_rule<hash_storage<T, Ptr, GetKey, GetValue, Hash, Eq>>
    : std::true_type {
  static constexpr type_hash_step steps[] = {"hash_storage", steps_of<T>};
};

struct string_type_hash_rule : std::true_type {
  static constexpr type_hash_step steps[] = {"string"};
};
template <typename Ptr>
struct type_hash_rule<generic_string<Ptr>> : string_type_hash_rule {};
template <typename Ptr>
struct type_hash_rule<basic_string<Ptr>> : string_type_hash_rule {};
template <typename Ptr>
struct type_hash_rule<basic_string_view<Ptr>> : string_type_hash_rule {};

struct cstring_type_hash_rule : std::true_type {
  static constexpr type_hash_step steps[] = {"cstring"};
};
template <typename Ptr>
struct type_hash_rule<generic_cstring<Ptr>> : cstring_type_hash_rule {};
template <typename Ptr>
struct type_hash_rule<basic_cstring<Ptr>> : cstring_type_hash_rule {};

template <typename T, typename SizeType, template <typename> typename Vec,
          std::size_t Log2MaxEntriesPerBucket>
struct type_hash_rule<
    dynamic_fws_multimap_base<T, SizeType, Vec, Log2MaxEntriesPerBucket>>
    : std::true_type {
  static constexpr type_hash_step steps[] = {
      "dynamic_fws_multimap", steps_of<Vec<SizeType>>, steps_of<Vec<T>>,
      prepend(Log2MaxEntriesPerBucket)};
};

template <std::size_t Bits, std::size_t Size>
struct type_hash_rule<bit_field_shape<Bits, Size>> : std::true_type {
  static constexpr type_hash_step steps[] = {"bitfield", append(Bits),
                                             append(Size)};
};

template <std::size_t Offset, std::size_t Size, std::size_t Alignment>
struct type_hash_rule<skipped_shape<Offset, Size, Alignment>> : std::true_type {
  static constexpr type_hash_step steps[] = {"skipped", append(Offset),
                                             append(Size), append(Alignment)};
};

inline constexpr auto const kNewType = std::numeric_limits<unsigned>::max();

// Continues the hash h with the steps of a type. Visited has
//   visited.enter(depth)  false: skip the steps of the next type
//   visited.insert(key)   the number of a type, kNewType on the first visit
//   visited.call(...)     runs a function that needs the map of the user
template <typename Visited>
constexpr hash_t hash_type(type_hash_steps const steps, hash_t h,
                           Visited& visited,
                           void const* const instance = nullptr,
                           unsigned const depth = 0U) {
  using kind = type_hash_step::kind;
  for (auto const* s = steps.begin_; s != steps.end_; ++s) {
    switch (s->kind_) {
      case kind::once: {
        auto const number = visited.insert(s->operand_);
        if (number != kNewType) {
          return hash_combine(h, number);
        }
        break;
      }
      // (Some hash functions hash the bytes of the number: its type matters.)
      case kind::append_hash:
        h = hash_combine(h, static_cast<hash_t>(s->operand_));
        break;
      case kind::append_size:
        h = hash_combine(h, static_cast<std::size_t>(s->operand_));
        break;
      case kind::prepend: h = hash_combine(s->operand_, h); break;
      case kind::type:
        for (auto i = std::size_t{0U}; i != s->count_ && visited.enter(depth);
             ++i) {
          h = hash_type(s->type_(), h, visited, nullptr, depth + 1U);
        }
        break;
      case kind::types:
        for (auto i = std::size_t{0U}; i != s->count_ && visited.enter(depth);
             ++i) {
          h = hash_type(s->types_[i](), h, visited, nullptr, depth + 1U);
        }
        break;
      case kind::call: h = visited.call(s->call_, instance, h); break;
    }
  }
  return h;
}

struct run_time_visited {
  static constexpr bool enter(unsigned) { return true; }

  unsigned insert(hash_t const key) {
    auto const [it, is_new] =
        done_.try_emplace(key, static_cast<unsigned>(done_.size()));
    return is_new ? kNewType : it->second;
  }

  hash_t call(type_hash_step::call_fn const fn, void const* const instance,
              hash_t const h) {
    called_user_ = true;
    return fn(instance, h, done_);
  }

  type_hash_map_t& done_;
  bool called_user_{false};
};

// -----------------------------------------------------------------------------
// The steps of a type that has no rule: its structure.
// -----------------------------------------------------------------------------

template <typename T>
constexpr bool needs_instance();

template <typename... T>
constexpr bool any_needs_instance(type_list<T...>) {
  return (needs_instance<T>() || ...);
}

// True if the user has a type_hash function for a member of T: its result can
// depend on the instance. (The elements of containers are new instances.)
template <typename T>
constexpr bool a_member_needs_instance() {
  if constexpr (type_hash_rule<T>::value || std::is_scalar_v<T> ||
                is_pointer_v<T>) {
    return false;
  } else if constexpr (std::is_array_v<T>) {
    return needs_instance<std::remove_extent_t<T>>();
  } else if constexpr (to_tuple_works_v<T>) {
    return any_needs_instance(hashed_members_t<T>{});
  } else {
    return false;
  }
}

template <typename T>
constexpr bool needs_instance() {
  if constexpr (has_no_user_type_hash_v<T>) {
    return a_member_needs_instance<T>();
  } else {
    return true;
  }
}

template <typename T>
hash_t hash_new_instance(void const*, hash_t const h, type_hash_map_t& done) {
  return type_hash(T{}, h, done);
}

template <typename T, std::size_t I>
hash_t hash_member(void const* const instance, hash_t const h,
                   type_hash_map_t& done) {
  return type_hash(std::get<I>(to_tuple(*static_cast<T const*>(instance))), h,
                   done);
}

template <typename T>
hash_t hash_elements(void const* const instance, hash_t h,
                     type_hash_map_t& done) {
  for (auto const& el : *static_cast<T const*>(instance)) {
    h = type_hash(el, h, done);
  }
  return h;
}

template <typename T>
struct new_instance_steps {
  static constexpr type_hash_step steps[] = {hash_new_instance<T>};
};

template <typename T>
struct pointer_steps {
  static constexpr type_hash_step steps[] = {once<T>(), "pointer",
                                             steps_of<remove_pointer_t<T>>};
};

template <typename T>
struct void_pointer_steps {
  static constexpr type_hash_step steps[] = {once<T>(), "void*"};
};

template <typename T>
struct integer_steps {
  static constexpr type_hash_step steps[] = {once<T>(), "i", append(sizeof(T))};
};

template <typename T>
struct scalar_steps {
  static constexpr type_hash_step steps[] = {once<T>(),
                                             append_name_and_size<T>()};
};

template <typename T, bool NeedsInstance = needs_instance<T>()>
struct array_steps;

template <typename T, std::size_t Size>
struct array_steps<T[Size], false> {
  static constexpr type_hash_step steps[] = {
      once<T[Size]>(), "struct", {steps_of<T>, Size}};
};

template <typename T, std::size_t Size>
struct array_steps<T[Size], true> {
  static constexpr type_hash_step steps[] = {once<T[Size]>(), "struct",
                                             hash_elements<T[Size]>};
};

template <typename... Member>
constexpr type_hash_step members_step(type_list<Member...>) {
  return steps_of_all<Member...>;
}

template <typename T>
struct struct_steps {
  static constexpr type_hash_step steps[] = {
      once<T>(), "struct", members_step(hashed_members_t<T>{})};
};

template <typename T, std::size_t I, typename Member>
constexpr type_hash_step member_step() {
  if constexpr (needs_instance<Member>()) {
    return hash_member<T, I>;
  } else {
    return steps_of<Member>;
  }
}

template <typename T, typename Members, typename Indices>
struct instance_steps;

template <typename T, typename... Member, std::size_t... I>
struct instance_steps<T, type_list<Member...>, std::index_sequence<I...>> {
  static constexpr type_hash_step steps[] = {once<T>(), "struct",
                                             member_step<T, I, Member>()...};
};

template <typename T, typename... Member>
constexpr type_hash_steps instance_steps_of(type_list<Member...>) {
  return instance_steps<T, type_list<Member...>,
                        std::index_sequence_for<Member...>>::steps;
}

// The steps of T without the type_hash function of the user for T itself.
template <typename T>
constexpr type_hash_steps own_steps_of() {
  if constexpr (type_hash_rule<T>::value) {
    return type_hash_rule<T>::steps;
  } else if constexpr (is_pointer_v<T>) {
    if constexpr (std::is_void_v<remove_pointer_t<T>>) {
      return void_pointer_steps<T>::steps;
    } else {
      return pointer_steps<T>::steps;
    }
  } else if constexpr (std::is_integral_v<T>) {
    return integer_steps<T>::steps;
  } else if constexpr (std::is_array_v<T>) {
    return array_steps<T>::steps;
  } else if constexpr (std::is_scalar_v<T> || !to_tuple_works_v<T>) {
    static_assert(std::is_scalar_v<T> || to_tuple_works_v<T>,
                  "Please implement custom type hash.");
    return scalar_steps<T>::steps;
  } else if constexpr (a_member_needs_instance<T>()) {
    return instance_steps_of<T>(hashed_members_t<T>{});
  } else {
    return struct_steps<T>::steps;
  }
}

template <typename T>
CISTA_TYPE_HASH_CONSTEXPR type_hash_steps steps_of() {
  using Type = decay_t<T>;
  if constexpr (needs_instance<Type>()) {
    return new_instance_steps<Type>::steps;
  } else {
    return own_steps_of<Type>();
  }
}

}  // namespace detail

template <typename T, typename Map>
detail::type_hash_result_t<Map> type_hash(
    T const& el, hash_t const h, Map& done,
    detail::overload_type_hash_instead_of_specializing_it) noexcept {
  auto visited = detail::run_time_visited{done};
  return detail::hash_type(detail::own_steps_of<decay_t<T>>(), h, visited,
                           std::addressof(el));
}

namespace detail {

template <typename Offset = offset_t>
constexpr hash_t combine_offset_size(hash_t const h) {
  return sizeof(Offset) == 8U ? h : hash_combine(h, sizeof(Offset));
}

struct run_time_type_hash_result {
  hash_t h_;
  bool called_user_;  // a type_hash function of the user
};

inline run_time_type_hash_result compute_type_hash(
    type_hash_steps const steps) {
  auto done = type_hash_map_t{};
  auto visited = run_time_visited{done};
  auto const h = combine_offset_size(hash_type(steps, BASE_HASH, visited));
  return {h, visited.called_user_};
}

inline hash_t run_time_type_hash(type_hash_steps const steps) {
  return compute_type_hash(steps).h_;
}

#if CISTA_HAS_CT_TYPE_HASH
// The types visited during constant evaluation, in a hash table. Gives up (the
// hash is then computed at run time) before the evaluation hits one of the
// limits of GCC: 512 nested calls, 262144 iterations of a loop, 33554432
// operations.
struct constant_visited {
  static constexpr auto const kCapacity = std::size_t{16384U};
  static constexpr auto const kMaxDepth = 300U;
  static constexpr auto const kMaxVisits = 65536U;

  constexpr bool enter(unsigned const depth) {
    ok_ = ok_ && depth != kMaxDepth && ++visits_ != kMaxVisits;
    return ok_;
  }

  constexpr unsigned insert(hash_t const key) {
    auto i = key % kCapacity;
    for (; numbers_[i] != 0U; i = (i + 1U) % kCapacity) {
      if (keys_[i] == key) {
        return numbers_[i] - 1U;
      }
    }
    keys_[i] = key;
    numbers_[i] = ++size_;
    ok_ = ok_ && size_ != kCapacity / 2U;
    return kNewType;
  }

  constexpr hash_t call(type_hash_step::call_fn, void const*, hash_t const h) {
    ok_ = false;
    return h;
  }

  hash_t keys_[kCapacity]{};
  unsigned numbers_[kCapacity]{};  // from 1, 0: free
  unsigned size_{0U}, visits_{0U};
  bool ok_{true};
};

struct ct_type_hash_result {
  hash_t h_;
  bool ok_;
};

template <typename T>
constexpr ct_type_hash_result ct_type_hash() {
  auto visited = constant_visited{};
  auto const h = hash_type(steps_of<T>(), BASE_HASH, visited);
  return {combine_offset_size(h), visited.ok_};
}

template <typename T>
inline constexpr auto ct_type_hash_result_v = ct_type_hash<T>();
#endif

}  // namespace detail

#if CISTA_HAS_CT_TYPE_HASH
// True if type_hash_v<T> exists: no type reachable from T has a user type_hash
// overload, and the types are not too many for constant evaluation.
template <typename T>
inline constexpr bool has_ct_type_hash_v =
    detail::ct_type_hash_result_v<decay_t<T>>.ok_;

// type_hash<T>() as a constant: `static_assert(type_hash_v<T> == ...)` pins
// the wire format of T.
template <typename T>
inline constexpr hash_t type_hash_v = []() {
  static_assert(has_ct_type_hash_v<T>,
                "type_hash_v: a type reachable from T has a user type_hash "
                "overload, or there are too many types; use type_hash<T>()");
  return detail::ct_type_hash_result_v<decay_t<T>>.h_;
}();
#endif

template <typename T>
hash_t type_hash() {
#if CISTA_HAS_CT_TYPE_HASH
  if constexpr (has_ct_type_hash_v<T>) {
    return type_hash_v<T>;
  } else
#endif
  {
    // A function of the user may return something else the next time.
    static auto const first = detail::compute_type_hash(detail::steps_of<T>());
    return first.called_user_
               ? detail::run_time_type_hash(detail::steps_of<T>())
               : first.h_;
  }
}

}  // namespace cista

#undef CISTA_TYPE_HASH_CONSTEXPR
