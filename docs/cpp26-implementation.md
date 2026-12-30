# C++26 reflection engine

Cista is a C++17 library. Compiled as C++26 by GCC 16 or newer with
`-freflection`, it reads types with static reflection (P2996) and analyses them at
compile time. More types work without extra code, and the generated code leaves
out work that the analyses prove unnecessary.

*Baseline* means commit `4d94489`, the last one before this work.

**Using it:**
[1 Overview](#1-overview) ·
[2 Getting started](#2-getting-started) ·
[3 Supported types](#3-supported-types) ·
[4 Annotations](#4-annotations) ·
[5 Names and printing](#5-names-and-printing) ·
[6 Hashes and versions](#6-hashes-and-versions) ·
[7 Deterministic output](#7-deterministic-output) ·
[8 Changes for existing code](#8-changes-for-existing-code)

**How it works:**
[9 Reading a type](#9-reading-a-type) ·
[10 Engine](#10-engine)

**Reference:**
[11 Performance](#11-performance) ·
[12 Tests](#12-tests) ·
[13 Known limits](#13-known-limits) ·
[14 Source map](#14-source-map) ·
[15 Background](#15-background)

## 1. Overview

The first column is the baseline, built as C++17. The other three are the builds of
this version. Both C++26 columns need GCC 16.

| | Baseline | C++17 | C++26 | C++26 and `-freflection` |
|---|---|---|---|---|
| Wire format | reference | identical ¹ | identical ¹ | identical ¹ |
| Save speed: mean, median ² | 1× | 1.7×, 1.3× | 1.7×, 1.4× | 2.5×, 1.7× |
| Load speed: mean, median ² | 1× | 3.8×, 4.1× | 3.9×, 4.4× | 7.3×, 7.1× |
| Compile time, 30 wide structs (section 11.2) | 30.9 s | 4.5 s | 4.5 s | 3.8 s |
| More than 128 members, empty bases, C-array members (section 3) | no | no | yes | yes |
| Bases with data, private members | `cista_members()` | `cista_members()` | `cista_members()` | `cista_members()` or an annotation |
| Skipped members, strict enums, schema hash | no | no | no | yes |
| Member names at compile time | no | no | no | yes |
| Type hash as a constant | no | GCC 12 or newer | yes | yes |
| `mode::ZERO_PADDING` | no | yes ³ | yes ³ | yes |

¹ Except some wide strings and unused `rtree` entries (rule 1 below).

² Geometric mean and median of the speedups over the workloads of section 11.1, with
GCC 16 at `-O2`. The two `msg-version` workloads gain about 18× and 6× when saving and
lift that mean: the median is what a typical workload gains. With Clang, the C++17
build gains less (section 11.1).

³ Some types with `cista_members()` need a hook (section 7).

Clang and MSVC use the C++17 implementation in every language mode. The changes of
sections 7, 8.1 and 10.4 apply to them as well.

Three rules hold in every build, with the exceptions named here:

1. **The wire format does not change.** For every type that C++17 accepts, all
   builds of a compiler produce the same type hashes and the same bytes. Compared
   with the baseline, only two things differ: some wide strings, whose old buffers
   could not be loaded, and unused `rtree` entries, which carry no data (section 8).
   Between compilers, some type hashes differ, as they did before (section 13).
2. **Unknown means "do the work".** An analysis only skips something it can prove
   to be redundant. It assumes nothing about types with user-written serialization
   functions.
3. **No member is lost silently.** A type that cannot be read completely is a compile
   error, when saving and when loading. C++26 builds without reflection miss one case
   (section 13), and all builds without it rely on a complete hook for `ZERO_PADDING`
   (section 7).

Rules 1 and 2 have one condition in reflection builds: user-written functions must
be overloads (section 8.2). The engine leaves out a specialization that returns
`generic_tag<T>` without a diagnostic, and the output then differs.

## 2. Getting started

With the sources in `cista/`:

```sh
g++-16 -std=c++26 -freflection -O2 -Icista/include main.cc
```

```cpp
#include "cista/serialization.h"

namespace data = cista::offset;

class [[=cista::attr::reflect]] route {  // reads private members, too
public:
  route() = default;
  route(data::string name, data::vector<std::int32_t> stops)
      : name_{std::move(name)}, stops_{std::move(stops)} {}
  data::string const& name() const { return name_; }

private:
  data::string name_;
  data::vector<std::int32_t> stops_;
  [[=cista::attr::skip]] std::int64_t cache_{0};  // not stored
};

int main() {
  constexpr auto const MODE =
      cista::mode::WITH_STATIC_VERSION | cista::mode::WITH_INTEGRITY;
  auto const s1 = route{"S1", {1, 2, 3}};
  auto const buf = cista::serialize<MODE>(s1);
  auto const* loaded = cista::deserialize<route, MODE>(buf);
  return loaded->name() == "S1" ? 0 : 1;
}
```

Existing code needs no annotations: plain structs work as before. Before you
switch, read section 8.

**Single header.** `cista.h` works in the same way, if it was generated from this
version. `cmake --build build --target cista-single-header` writes it to the build
directory, with every CMake generator. The `cista.h` of a release from before this
work has no engine.

**CMake.** The `cista` target stays at C++17 and never adds `-freflection`. Your
own target decides:

```cmake
target_link_libraries(app PRIVATE cista)
target_compile_options(app PRIVATE -std=c++26 -freflection)
```

The CMake options `CISTA_REFLECTION` and `CISTA_BINDING_PACKS` take `AUTO`, `ON` or
`OFF`. `OFF` defines the matching `CISTA_NO_*` macro for users of the target. `ON`
fails at configure time if the compiler lacks the feature.

**Macros.** `static_assert(CISTA_HAS_REFLECTION);` checks that reflection is active.
`CISTA_BACKEND` is 2 with the reflection engine, 1 with binding packs and 0 with the
C++17 implementation (section 9.1).

| Define | Effect |
|---|---|
| `CISTA_NO_REFLECTION`, `CISTA_NO_BINDING_PACKS` | never use that backend (section 9) |
| `CISTA_PORTABLE` | types that C++17 cannot read are compile errors in C++26 builds, too |
| `CISTA_NO_CT_TYPE_HASH` | compute type hashes at run time |
| `CISTA_NO_VERBATIM`, `CISTA_NO_PTR_ELISION`, `CISTA_NO_CHECK_ELISION` | turn off one analysis (section 10) |
| `CISTA_ENGINE_CONSERVATIVE` | turns off all three; the output does not change |

**CUDA.** If `__CUDACC__` is defined, reflection is never used, whatever the flags.

## 3. Supported types

| Type | C++17 | C++26 | C++26 and reflection |
|---|---|---|---|
| Plain aggregate, up to 128 members | yes | yes | yes |
| More than 128 members | no | yes | yes |
| Empty base class | no | yes | yes |
| All data in one base class (`struct d : b {}`) | no | yes | yes |
| C-array members (`int a[3]`) | no ¹ | yes | yes |
| Bases with data, private members, non-aggregates | `cista_members()` | `cista_members()` | `cista_members()` or `reflect` |
| Bit-fields, anonymous struct or union members | no | no | `reflect` |

¹ Except arrays with one element, and arrays that `cista_members()` returns. They
keep their C++17 hashes in every build.

`reflect` is the annotation of section 4. The hashes of types that only C++26
builds accept are new wire format and are pinned by tests.

Saving or loading these types is a compile error, because data would be lost or read
wrongly:

- **Data members in more than one class of the hierarchy.** Mark the type `reflect` or
  implement `cista_members()`. Comparing, hashing, printing and `for_each_field`
  reject such a type, too.
- **Inherited members that are not public.** The same two solutions apply. With
  `reflect`, mark both classes.
- **A plain struct that holds a type which is not standard-layout**: as a member, in
  an `array`, in a `pair` or in a C array. A plain aggregate must be a standard-layout
  type, as in the baseline, and such a struct is not. A `reflect` type with members in
  two classes, or with public and private members, is not standard-layout. The same two
  solutions apply to the struct that holds it.
  Holding the type in a `vector`, `unique_ptr`, `optional`, `tuple`, `variant` or hash
  map has no such effect.
- **All members inherited from a class with serialization functions of its own**,
  such as `struct ids : vector<int> {}`. Read member by member, those functions
  would not be called. Mark the type `reflect`, make the base class a member, or
  implement `cista_members()` or the functions for the type. Without reflection, a
  C++26 build finds this for Cista's containers only: if the base is a class of
  yours, it reads the members and does not call your functions.

If a type has no serializer, the error when saving names the path to it. `[]` is an
element or the content of a container, `::first` and `::second` are the parts of a pair,
and `<1>` is the second type of a tuple or variant:

```
cista: app::graph::edges[]::f (type app::foo) has no serializer; implement
cista_members() or serialize() for it, or mark it [[=cista::attr::reflect]]
```

If a struct is not standard-layout because of a member, the path leads to the member if
Cista cannot read the member's type either. If it can, because the type is marked
`reflect` for example, the path ends at the struct.

The error when loading has the same form, but its path starts at the type that cannot be
read or at the struct that holds it:

```
cista: app::holder::t_ (type app::secret) cannot be loaded; implement
cista_members() or deserialize() for it, mark it [[=cista::attr::reflect]], or
implement an empty check_state() if loading has nothing to do
```

Without reflection, the messages do not name the type: look for it in the compiler's
list of instantiations.

One function of your own for a type is enough to load it: `deserialize`,
`convert_endian_and_ptr`, `check_state` or `recurse`. If loading has nothing to do, use
an empty `check_state`: Cista still checks that the object lies in the buffer, which an
empty `deserialize` can prevent.

A type that only has a `serialize` of its own can be loaded, too: Cista then checks that
it lies in the buffer, and converts and checks nothing inside of it. If that function is
limited to one target or mode, see section 13.

For a struct that Cista can read, a `check_state` of your own is an additional check:
Cista still converts and checks the members. For a `cista::strong` type it is not. Any
function of your own for the `strong` type takes over its value, so a `check_state` alone
switches off Cista's check of a string or pointer inside, also with `DEEP_CHECK`. To keep
that check, add a `recurse` that visits the value:

```cpp
using name = cista::strong<cista::offset::string, struct name_>;

template <typename Ctx>
void check_state(Ctx const& c, name* el) {
  c.require(!el->v_.empty(), "name is empty");
}
template <typename Ctx, typename Fn>
void recurse(Ctx&, name* el, Fn&& fn) {
  fn(&el->v_);
}
```

`check_state` runs before the value is converted and checked. So it must not follow
pointers inside of it.

## 4. Annotations

| Annotation | On | Effect |
|---|---|---|
| `reflect` | a class | its direct bases and all its members are read, private ones included |
| `skip` | a member of a `reflect` type | the member is not stored |
| `strict_enum`, `strict_flags` | an enum type or a member | loading rejects values that no enumerator has |
| `since{N}` | a member | schema evolution (section 6) |

All of them are in the namespace `cista::attr`:

```cpp
struct [[=cista::attr::reflect]] account : base {  // bases, private members
  account() = default;
private:
  std::int64_t balance_;
  [[=cista::attr::skip]] std::int64_t cache_;      // written as 0
  [[=cista::attr::strict_enum]] state state_;      // checked on load
};
```

Annotations exist only in reflection builds. Other builds reject code that uses
them instead of reading the type differently.

**`reflect`** (on a type) serializes the direct bases first, then all members,
private ones included. The hash and the bytes are the same as with a
`cista_members()` that lists the base first. A base class is read like a member of
its type: if it has private members, it needs `reflect` or `cista_members()` itself.
Polymorphic types, virtual bases, and unions that hold pointers or containers are
rejected. A type with reference members cannot be serialized, but it can be compared,
hashed and visited, by the value that the reference names.

**Bit-fields** of such types are copied with the bytes of their object, and compared
and hashed by value. Their widths are part of every hash. `for_each_field` and
`to_tuple` leave them out, because they cannot be bound to a reference.
`SERIALIZE_BIG_ENDIAN` is a compile error for them, because the bit order depends on
the ABI.

**`skip`** (on a member of a `reflect` type) excludes the member:

- It is written as 0 and left out of `cista::hashing` and `cista::equal_to`. Its
  type must tolerate being all zero.
- Loading throws if it is not 0 in the buffer. If you change a loaded object in
  place, reset its skipped members before you store the buffer again.
- All hashes of section 6 cover its position and size, and the two type hashes its
  alignment as well. Adding, removing, moving or resizing a skipped member therefore
  invalidates older buffers. Renaming it does not.
- Unused storage that could hold a skipped member is written as 0, too: free slots
  of a hash map or set, an empty `optional`, and the rest of a `variant`. Members
  that share bytes with a skipped member keep their values.
- Inside a union it is a compile error. Mark the union member itself `skip`, or
  implement `serialize()` for the union.
- In a type with `cista_members()` it is a compile error. Leave the member out of
  `cista_members()` instead: it is then copied as it is, not written as 0.

**`strict_enum`, `strict_flags`** make loading throw if a value is not an
enumerator, or has bits that no enumerator has. On an enum type, they apply wherever
a value is stored, except in a union: unions are copied as they are and never
checked. On a member, they apply to an enum, an enum bit-field or an array of enums.
On any other member, such as a `vector` of enums, they are a compile error: mark the
enum type instead. In types with `cista_members()` they also cover members that are not
listed.

`mode::UNCHECKED` and `mode::CAST` turn off the load checks for `skip` and strict
enums.

## 5. Names and printing

Reflection builds only. `cista.h` contains all of it. With the separate headers,
`print` and the `CISTA_PRINTABLE` macros need `cista/reflection/printable.h`, and
`member_index` needs `cista/reflection/member_index.h`:

```cpp
cista::field_names<point>();         // {"x", "y"}
cista::qualified_name<point>();      // "geo::point"
cista::for_each_field_named(p, [](std::string_view name, auto& value) {});
cista::member_index<&point::y>();    // 1, at compile time
cista::print(std::cout, p);          // {x=1, y=2}
```

`CISTA_PRINTABLE_NAMED(cls)` defines `operator<<` with member names.
`CISTA_PRINTABLE(cls)` prints values only, so that its output does not depend on the
build.

`member_index<&T::m>()` rejects types with `cista_members()`, which decides the
order of the members at run time. Use `cista::member_index(&T::m)` for them.

## 6. Hashes and versions

A buffer can store a hash of its type, which loading compares:

| Hash | Mode | Covers | Computed |
|---|---|---|---|
| `type_hash<T>()` | `WITH_VERSION` | structure | constant with GCC 12 or newer, else at run time |
| `static_type_hash<T>()` | `WITH_STATIC_VERSION` | structure, combined in another order | constant |
| `schema_hash_v<T>` | `WITH_SCHEMA_HASH` | structure, names and layout | constant, reflection only |

**Pin the wire format.** `cista::type_hash_v<T>` is the type hash as a constant:

```cpp
static_assert(cista::type_hash_v<my_root> == 0x226b2558b4431676ULL,
              "the wire format of my_root changed");
```

It needs GCC 12 or newer, in any language mode from C++17, and the default hash
FNV-1a. `type_hash<T>()` is computed at run time in two more cases: once, if the
type graph is too large for the constant evaluator (about 8,000 types, 300 nested
levels, or 65,000 members and array elements in total), and on every call, if a type
in the graph has a user `type_hash` overload, which may return something else each
time. In these two cases `type_hash_v<T>` does not compile, and
`cista::has_ct_type_hash_v<T>` is `false`. Neither of the two exists with Clang, MSVC or
an older GCC: check `CISTA_HAS_CT_TYPE_HASH` first in portable code.

**Schema hash.** `type_hash` ignores member names. After swapping two members of the
same type, old data loads into the wrong members. A member that was renamed because
its meaning changed goes unnoticed, too. `WITH_SCHEMA_HASH` also covers member names,
offsets, sizes, alignments and qualified type names. It describes every reachable
user type, including unions and types with their own `serialize`. Templates of Cista
and the standard library are described by name and arguments.

- It cannot be combined with `WITH_VERSION` or `WITH_STATIC_VERSION`.
- Builds without reflection read such buffers with `SKIP_VERSION`.
- It always uses FNV-1a, whatever `CISTA_HASH` is.
- `cista::schema_string<T>()` returns the text that is hashed.

**Schema evolution (prototype).** `[[=cista::attr::since{N}]]` marks a member that
was added in version N. `cista::layout_at_version_t<T, V>` is the layout that a
version-V writer used, and `cista::migrate<T>(old)` copies the members by name. This
works for flat structs only. The old layout keeps skipped members, bit-fields,
`alignas` and `[[no_unique_address]]`. One that cannot be reproduced, such as that of a
packed type, is a compile error.

## 7. Deterministic output

By default, bytes that carry no data are copied from memory as they are, except those
of unused `rtree` entries (section 8.1).
`mode::ZERO_PADDING` writes them as 0: padding, unused hash-map slots, unused `optional`
and `variant` storage, and unused entries of `rtree` nodes. Stray memory then does not
reach a file, except through the two cases below: unions, and types with
`cista_members()` whose padding is not known. Older readers accept these buffers.
Members that a derived class keeps in the tail padding of its base are not padding and
keep their value. Unions are always copied as they are, because nobody knows which
member is active: set all their bytes if the output has to be deterministic.

A type may leave members out of `cista_members()` on purpose. Those keep their
value, so a gap between listed members is only zeroed if it is known to be padding:

| Type with `cista_members()` | Reflection | Other builds |
|---|---|---|
| Trivially copyable | zeroed | zeroed if the compiler has `__builtin_clear_padding` or the type has the hook |
| Not trivially copyable | zeroed | zeroed if the type has the hook, else copied |

The hook is `cista_unlisted_members()`:

```cpp
struct bits {
  auto cista_members() { return std::tie(blocks_); }
  auto cista_unlisted_members() { return std::tie(size_); }
  data::vector<std::uint64_t> blocks_;
  std::uint32_t size_{0};  // copied, but not part of the type hash
};
```

Name **every** member that is left out, those of base classes included: builds
without reflection take a forgotten member for padding and write it as 0. Derived
classes do not inherit the hook.

## 8. Changes for existing code

### 8.1 In every build, C++17 included

**Source changes:**

- **`type_hash`:** overloads for your own types keep working. An explicit
  specialization no longer compiles: write an overload. A forward declaration in the
  old form no longer links: include `cista/type_hash/type_hash.h`.
  With GCC 12 or newer, declare the overload before the first use of `type_hash_v` for
  the type. That use fixes the constant, and `type_hash<T>()` then ignores a later
  overload without a diagnostic.
- **Loading a type that Cista cannot read** no longer compiles, such as a class with
  private members or with data in two classes. Before, only saving it was an error:
  loading accepted every buffer, and neither converted nor checked the pointers inside
  the type. Implement `cista_members()` or `deserialize()` for it, or an empty
  `check_state()` if loading has nothing to do. With `DEEP_CHECK`, this includes the
  types that non-owning pointers point to.
- **Bit-fields without reflection** no longer compile, whatever reads the members.
  Before, only loading failed to compile: saving threw an exception, and
  `cista::equal_to` could find two equal objects different. Use `reflect`. Without
  reflection, give the struct a constructor, `operator==`, a member function `hash()`,
  and `serialize` and `deserialize` of its own: Cista does not read the members of
  such a class. (For an aggregate, `cista::equal_to` ignores `operator==`.)
- **`serialization_context`** has a third template parameter, `TrackPointers`, with
  the default `true`.
- **Removed:** `serialization_context::compare`, and `cista::remove_all` for
  strings.

**Values and output:**

- **`cista::hashing`** hashes C arrays by value. A `char` array hashes like the
  string it holds, up to its first zero: `char name[16] = "abc"` now hashes like
  `"abc"`, which it compares equal to. `""` hashes like an empty string, and a
  literal with a zero inside like its first part: `"a\0b"` like `"a"`. Stored hashes
  of `char` arrays, of these two kinds of literals and of structs with C-array
  members change. Those of all other string literals do not.
- **`CISTA_PRINTABLE`** prints C arrays as `[7, 8, 9]` instead of an address. `char`
  arrays are still printed as text, but never beyond their end.
- **Wide strings:** the characters of `u16string` and `u32string` are aligned in the
  buffer. This changes only buffers in which they landed on a misaligned offset, and
  those failed the alignment check on load.
- **`rtree`:** entries that are not in use are written like empty ones, with their
  coordinates, and freed nodes are cleared, so that deleted data does not reach a
  buffer. This does not include `mm_rtree` (section 13).
- **`bitvec`:** `SERIALIZE_BIG_ENDIAN` converts the number of bits. Big-endian buffers
  with a `bitvec` that an older version wrote have to be written again.

**Stricter loading** (not with `UNCHECKED` or `CAST`):

- **`cista::strong`** with a value that is not a number, such as a string or a pointer:
  the value is checked. Before, loading ignored it. If you have a function of your own
  for the `strong` type itself, such as `serialize` or `convert_endian_and_ptr`, nothing
  changes: that function is responsible for the value. There is one exception: loading
  does not find a `serialize` that accepts only a target of your own, or only an
  unrelated mode (section 13). If it saves something other than the value, add an empty
  `check_state` for the `strong` type. Otherwise the buffer is loaded as if it held the
  value.
- **`bitvec`** must have exactly the blocks that its number of bits needs.
- **Owned memory:** all vectors, strings, `unique_ptr`s and hash tables together cannot
  own more bytes than the buffer has. So a small buffer cannot make loading visit the
  same elements again and again.
- **Everything that has been converted** is checked once more in a second pass, also
  without `DEEP_CHECK` (section 10.3). Your own hooks see both passes.
- **Your own containers** can have a function `bool cista_is_consistent() const`. Loading
  calls it after the members have been converted and checked.
- **`rtree`** must have a valid structure: node kinds and sizes, links, height, number
  of entries and the free list.

**New:** `rtree` works with `SERIALIZE_BIG_ENDIAN`, and so does a `strong` string or
vector. A `strong` raw pointer is converted when loading. `free_self_allocated` frees the
value of a `strong`. `cstring` and `std::pair` work with `WITH_VERSION`.
`cista::type_hash_map_t` names the map that `type_hash` overloads take.

### 8.2 In reflection builds only

The engine asks the compiler which function a call would pick (section 10.1). Code
that customizes `serialize`, `deserialize`, `convert_endian_and_ptr`, `check_state` or
`recurse` must follow three rules:

- **Write overloads, not specializations.** The engine does not see specializations.
  One that returns `void` does not compile. One that returns `generic_tag<T>` compiles
  and is left out **without a diagnostic**.
- **Do not end a function that returns `void` with** `return cista::serialize(...);`:
  that does not compile. Drop the `return`, or return `auto`.
- **Forward declarations** of Cista's generic functions must return
  `cista::detail::generic_tag<T>`, with the `T` of the parameter. It is `void` in
  other builds, so this declaration works everywhere.

The return type of an overload is free.

An overload in the accepted form:

```cpp
struct handle {
  std::int32_t fd_;
  data::string name_;
};

template <typename Ctx>
void serialize(Ctx& c, handle const* el, cista::offset_t const pos) {
  c.write(pos + offsetof(handle, fd_), std::int32_t{-1});  // not stored
  cista::serialize(c, &el->name_, pos + offsetof(handle, name_));  // no `return`
}
```

### 8.3 Mixing builds

Translation units with and without reflection can be linked into one program. Both
versions of a function write the same bytes, although this formally violates the
one-definition rule.

## 9. Reading a type

### 9.1 Backends

| Backend | Selected when | How it reads members |
|---|---|---|
| Reflection engine | GCC 16 or newer, `-std=c++26 -freflection` | `std::meta`, plus the analyses of section 10 |
| Binding packs | GCC 16 or newer, `-std=c++26` without reflection | `auto& [...p] = t;` (P1061), no analyses |
| Legacy | everything else | C++17: counts the members, then a generated ladder of structured bindings |

`reflection/backend.h` selects one from feature-test macros.
`cista::active_reflection_backend` and the macro `CISTA_BACKEND` name it. Clang also
offers packs, as an extension in older modes, but using them would change the
backend of existing Clang users.

### 9.2 Classification

Replacing structured bindings by a plain list of data members would drop base-class
members silently. The engine therefore classifies a type first. The first match
wins:

1. **User overload** for any customisation point: it is called, and nothing is
   assumed about the type.
2. **`cista_members()`**: the members are what that function returns. The analyses
   use the types in the returned tuple.
3. **Cista container**: its own functions, and its container model (10.2).
4. **Scalar, pointer, union, C array**: handled directly, arrays element by element.
5. **`reflect` type**: direct bases, then all members.
6. **Plain aggregate**: an aggregate that is a standard-layout type (section 3). It is
   read by the rule of structured bindings, which is that all data members belong to
   one class of the hierarchy.
7. **Anything else**: a compile error.

### 9.3 Type model

`reflection/type_model.h` holds the member and layout queries on `std::meta`. As
constants per type, it provides the serialized subobjects (`fields_v`), bit-fields,
skipped members, padding ranges, and the bytes that members share through tail
padding or `[[no_unique_address]]`.

Several properties of GCC 16 shape this code. Keep them in mind when you change it:

- **Queries are slow.** Asking for members and annotations costs the most, so each type is
  scanned once (`type_scan_v`). Calls of `consteval` functions are not cached, so
  everything used per member is a variable template.
- **Both sides of `if constexpr (a && b)` are instantiated**, even if `a` is false. An
  expensive `b` belongs in a nested `if constexpr`.
- **Local classes are confused.** The mangled name of a member reflection leaves out the
  function that encloses a local class
  ([GCC PR 127002](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=127002), open on
  2026-12-24). Two function-local classes of the same name and shape have two effects:
  - `std::define_static_array` returns the array of the first class for the second.
    `detail::static_array` replaces it, and a regression test covers the case.
  - Two instances of a template that takes only the member get the same symbol, which
    the assembler rejects. Such a template must also take the class as a type parameter,
    as `shared_bytes_v<T, M>` does.
- **Constant evaluation has a step budget.** An array is analysed once for its element
  type. Padding lists with more than 256 possible entries are built at run time.
- **A lambda that captures reflections** can only be called during constant evaluation.
  Reach them through a variable template instead.
- **`std::array<std::meta::info, 0>` has no usable `operator[]`.** Types without members
  need a guard.
- **Annotation values cannot point to a string literal.** Such an annotation compiles, but
  reading it back fails. Point to a named array, or use `std::define_static_string`.
- **`identifier_of` throws for unnamed members.** Ask `has_identifier` first.
- **`__has_include(<meta>)` is true even in C++17**, so it cannot detect reflection.
  `backend.h` uses the feature-test macros.

### 9.4 Type hash

Every type is described as a list of steps, with one rule per container
(`type_hash_rule`). One function reads the steps, during constant evaluation and at
run time. No instance of the type is created, so types without a default constructor
work. Only a user `type_hash` overload in the type graph still needs instances.

Clang always evaluates the steps at run time, once per type. It instantiates a
`constexpr` function as soon as it is named, GCC only when it is called. A large type
graph would therefore hit a compiler limit with Clang, where GCC can give up and fall back
to run time.

`static_type_hash` is separate code (`type_hash/static_type_hash.h`), because it combines
the same facts in another order. Both take the members from
`type_hash/hashed_members.h`.

## 10. Engine

None of this needs configuration, and none of it changes an output byte, as long as
user functions follow section 8.2.

### 10.1 Overload detection

The engine may only skip work that Cista's own functions would do. It asks the
compiler which function a call would pick (`engine/overload_query.h`), in a namespace
that adds one candidate: a twin of the generic function, which differs from it only in
being constrained.

| The call picks | It is |
|---|---|
| the twin | Cista's generic function: the twin is preferred to it, and to nothing else |
| a function that returns `detail::cista_overload<T>` | probably Cista's overload for the container `T`: see below |
| anything else, or it is ambiguous | a user function |

So the return type of a user function does not matter for your own types. If a call
returns `cista_overload<T>`, it is asked a second time, now with twins of Cista's
container overloads. Only if it picks one of them, it is Cista's: a user function for
`vector<my_type>`, or for `pair<my_type, V>` with any `V`, is more specialised than the
twin. A container without a twin counts as a user function, so that nothing is
skipped, and `container_model_test.cc` fails.

Overloads for enums, for a non-const pointer, for one context type only, for
`serialization_context<Target, Mode>&` and with constraints are detected, too.

Cista's generic functions return `detail::generic_tag<T>` in reflection builds, so
that a specialization that returns `void` does not compile instead of being left out.
Without reflection nothing asks, and both types are `void`: code that declares the
generic functions with `void` keeps working there.

**`type_hash` overloads** are found in another way, in every build, because `type_hash`
has to return the hash. Cista's own function takes the map of visited types as a template
parameter. Two probe functions, which are declared but never defined, take a map type of
their own:

- The first takes the object as `T const volatile&`. A user overload fits the object
  better and the probe fits the map better, so the call is ambiguous if there is one.
- The second finds overloads that take the object by value. It takes an `any_type`, which
  every type converts to.

If only the probe fits, no user overload exists and the hash can be a constant.

**Types that nothing can load** are found in every build, too, C++17 included
(`can_be_loaded`). For a class that Cista cannot read, it asks for each function whether
anything but the generic one fits. It uses twins without constraints: if only the generic
function fits, it and its twin fit equally well, and the call is ambiguous.

Loading does not know how a buffer was written. So the question for `serialize` is asked
for all targets of Cista (`buf<byte_buf>`, `file`, `buf<mmap>`) and three modes: the
flags of the mode for loading that saving has, too, then `NONE`, then the mode for
loading. The order matters for a function that returns `auto`, because the question
compiles its body: flags that only loading has come last, and only if nothing else fits.
If there is a function for loading, nothing asks for `serialize` at all.
The same questions decide whether Cista loads the value of a `strong`
(`visits_strong_value`): only if they find no function for the `strong` type itself.

### 10.2 Container model

`engine/container_model.h` describes every container once: where it keeps its
children, their types, the numbers it converts itself, and its pointer.

| Storage | Containers |
|---|---|
| `object`: children inside, all alive | `array`, `pair`, `tuple`, `strong`, `bitset`, `bitvec`, `chrono` types |
| `tagged`: children inside, a tag says which one is alive | `optional`, `variant` |
| `block`: children in a block behind a pointer | `vector`, `unique_ptr`, hash maps and sets |
| `other`: never skipped as a whole | strings, `mutable_fws_multimap` |

All analyses derive their answer from this description. Containers built on
`cista_members()`, such as `nvec` and `vecvec`, need no entry.

### 10.3 Analyses

**Verbatim when saving.** A type is verbatim if its serialized bytes are its memory
bytes: integers without endian conversion, floats, enums, unions, and everything
composed only of those. Children are always written as part of their parent's block
copy, so a verbatim child is already complete and is not visited. A `vector` of
verbatim elements is saved with one copy.

**Verbatim when loading.** A type is verbatim if loading it would convert, check and
visit nothing. The check of the parent already covers its memory. A `vector` of such
elements is loaded with one bounds check, whatever its size. `optional` and `variant`
are never verbatim here, because their tag has to be checked. The same is true for
`bool`, which has to be 0 or 1, and for types with a `cista_is_consistent()`, unless the
mode is `UNCHECKED`.

**Pointer elision.** The serialization context records where objects were written, so
that raw pointers and `offset_ptr` can be resolved later. A search through the type
graph decides whether such a pointer can be reached from the root. If not, the
recording is compiled out (`TrackPointers` is `false`).

**Check elision.** Members and elements lie inside an object that has just been
checked, so they get no bounds and alignment check of their own. Pointers read from
the buffer are always checked. There is no elision for types with `cista_members()` or
user overloads, which could refer to any address.

**Second pass.** It finds objects that changed after they were checked: in a crafted
buffer, two objects can share memory, and converting one in place then changes the
other. With `DEEP_CHECK`, it also follows non-owning pointers. Without `DEEP_CHECK`, it
only runs if the first pass has converted something. It is compiled out if loading
converts nothing in place and, with `DEEP_CHECK`, no non-owning pointer is reachable. It
therefore stays for `cista::raw` containers, whose pointers are converted, and for
containers with `SERIALIZE_BIG_ENDIAN`. If the first pass converts something,
`cista_is_consistent()` is only called in the second one.

**Deeply nested data.** Loading descends into 32 nested containers. What lies deeper is
put into a queue, and so are the targets of non-owning pointers. A crafted buffer cannot
use up the stack.

To visit each object once, `DEEP_CHECK` remembers pairs of an address and a type. In every
build, the type is identified by the address of a variable (`type_id_v<T>`), not by its
type hash, which is cheaper and cannot collide.

**Bitwise equality.** `cista::equal_to` uses one `memcmp` for types without padding
whose leaves are all integers or enums without a user `operator==`.

**Switches.** `CISTA_NO_VERBATIM` turns off both verbatim analyses,
`CISTA_NO_CHECK_ELISION` check elision, and `CISTA_NO_PTR_ELISION` pointer elision
and the removal of the second pass. Bitwise equality has no switch.

**What each analysis contributes.** Instructions per operation at `-O2`, measured with
these switches on 2026-12-26. The bytes are the same in every column.

| Workload | | Engine | No verbatim | No pointer elision | No check elision | All off |
|---|---|---:|---:|---:|---:|---:|
| `pods` | save | 14.5 M | 194.5 M | 14.5 M | 14.5 M | 194.5 M |
| | load | 379 | 379 | 379 | 386 | 416.0 M |
| `pods-big-endian` | load | 48.0 M | 48.0 M | 48.0 M | 240.0 M | 292.0 M |
| `recs` | save | 67.1 M | 94.4 M | 67.1 M | 67.1 M | 94.4 M |
| | load | 55.1 M | 55.1 M | 55.1 M | 67.4 M | 133.2 M |
| `forest` | save | 65.6 M | 87.6 M | 174.4 M | 65.6 M | 205.7 M |
| | load | 20.0 M | 20.0 M | 20.0 M | 29.0 M | 56.5 M |
| `forest-deep-check` | load | 20.0 M | 20.0 M | 40.0 M | 29.0 M | 101.5 M |
| `indexed-pods` | save | 3.6 M | 48.6 M | 86.2 M | 3.6 M | 129.2 M |

When loading, the verbatim analysis and check elision overlap: without the checks, the
compiler removes the empty loop itself. Turning off either one alone costs little for
`pods`, turning off both costs everything.

### 10.4 Faster in every build

Type hashes are constants or computed once. `buf::write` appends without zero-filling
first, if the buffer has an `insert` like that of `std::vector`. Other buffers, such as
`cista::mmap`, are still resized first and then written. The header of a vector or
string is one write. Endianness is converted in blocks of 64 elements for integer
vectors and wide strings. Counting members takes a logarithmic number of steps, and wide
structs are read without building tuples.

An `rtree` node only writes what differs from the copy of all nodes that the vector has
made, and clears unused entries in blocks. With integers as entries, and without
`SERIALIZE_BIG_ENDIAN` or `ZERO_PADDING`, a node of the default size needs at most four
writes instead of about 65 with the baseline. This matters most for a
`cista::file`, where every write is a seek, too: the workload `rtree-file` of section
11.1 is saved 15× as fast. In memory, the gain depends on the size of the tree. Entries
with pointers gain less, and nothing in C++17, because each of them is still written on
its own.

`CISTA_COLD` keeps the functions that only throw out of line, and `CISTA_FLATTEN`
inlines everything that `buf::write` calls. Other paths depend on what the compiler
inlines, which shows when loading without reflection (section 11.1).

## 11. Performance

Measured on 2026-12-27 on an AMD Ryzen 7 7840HS with GCC 16.2, against the baseline
in C++17. All builds wrote identical bytes for all 19 workloads. The builds ran in
turn, in four rounds of two runs each, and the best time counts.

This section is a summary. The [performance report](cpp26-performance-report.md) has the
complete tables: times and instructions per workload at `-O2`, times at `-O3`, compile
time at `-O0` and with Clang, the data of each workload and the method. Both were
measured on `6954641`.

### 11.1 Run time

Geometric mean of the speedup in wall time. The load columns leave out `pods` and
`indexed-pods`, whose constant-time load would dominate them, and the save columns
`rtree-file`, the only workload that saves to a file.

| Build | Save `-O2` | Load `-O2` | Save `-O3` | Load `-O3` |
|---|---:|---:|---:|---:|
| C++17 | 1.70× | 3.76× | 1.62× | 2.73× |
| C++26, binding packs | 1.70× | 3.89× | 1.62× | 2.83× |
| C++26, reflection engine | 2.48× | 7.27× | 2.33× | 6.11× |
| C++17, Clang 23 (against the baseline with Clang) | 1.39× | 2.22× | 1.44× | 2.26× |

The medians for saving and loading at `-O2` are 1.3× and 4.1× without reflection,
1.7× and 7.1× with the engine, and 1.07× and 1.9× with Clang. The save medians are
lower than the means, because the two `msg-version` workloads gain far more than the
others.

At `-O3` the baseline gains more than the new code does. In C++17, six loads are
even slower at `-O3` than at `-O2`, by 19% to 76%: `pods` takes 17.1 ms instead of
9.8 ms.

Per workload at `-O2`: the time of the baseline, and the speedup.

| Workload | Save: baseline | C++17 | Engine | Load: baseline | C++17 | Engine |
|---|---:|---:|---:|---:|---:|---:|
| `pods`: 2 M plain structs | 81.7 ms | 1.4× | 1.6× | 81.8 ms | 8.4× | constant |
| `pods-big-endian` | 81.2 ms | 1.4× | 1.4× | 73.8 ms | 8.3× | 25.2× |
| `recs`: 300 k structs with string and vector | 38.2 ms | 1.2× | 1.2× | 29.9 ms | 5.8× | 12.7× |
| `forest`: 500 k `unique_ptr` | 27.5 ms | 1.2× | 7.3× | 15.3 ms | 6.4× | 19.1× |
| `forest-deep-check` | 25.8 ms | 1.1× | 7.2× | 27.4 ms | 6.3× | 34.5× |
| `msg`: one small message | 39 ns | 1.6× | 1.8× | 61 ns | 2.4× | 2.4× |
| `msg-version` | 475 ns | 18.1× | 19.5× | 534 ns | 19.8× | 22.6× |
| `msg-version-integrity` | 531 ns | 6.1× | 6.0× | 531 ns | 6.1× | 6.4× |
| `msg-static-version` | 41 ns | 1.6× | 1.7× | 70 ns | 2.6× | 2.9× |
| `strings`: 300 k | 2.92 ms | 1.5× | 1.6× | 4.49 ms | 3.2× | 3.0× |
| `deep-nesting`: vectors in 3 levels | 1.86 ms | 1.6× | 1.7× | 4.31 ms | 5.0× | 7.7× |
| `raw-pointers`: 100 k graph nodes | 6.45 ms | 1.1× | 1.2× | 6.50 ms | 5.0× | 6.5× |
| `hash-map`: 200 k plain entries | 1.65 ms | 1.3× | 3.7× | 4.01 ms | 3.2× | 8.4× |
| `hash-map-strings`: 100 k string keys | 1.66 ms | 1.3× | 1.4× | 2.19 ms | 2.2× | 2.3× |
| `indexed-pods`: 500 k `cista::indexed` | 31.6 ms | 1.3× | 5.6× | 20.2 ms | 7.6× | constant |
| `ints-big-endian`: 5 M integers | 8.44 ms | 1.2× | 1.2× | 3.48 ms | 1.0× | 2.7× |
| `wide-strings`: 100 k UTF-16 strings | 3.12 ms | 2.5× | 2.5× | 3.78 ms | 1.2× | 8.7× |
| `rtree`: 500 k integers, a third deleted | 7.93 ms | 0.95× | 0.95× | 0.54 ms | 1.7× | 4.1× |
| `rtree-file`: 50 k, saved to a file | 181 ms | 15.5× | 15.5× | | | |

- Loading `pods` takes 200 to 300 ns with the engine, whatever the size.
- The two `msg-version` workloads gain most, because their type hash is no longer
  computed for every message.
- With GCC, one workload is slightly slower than the baseline: saving `rtree`, by 5% to
  7%. Its 18 MB are just more than the cache of this CPU holds, and copying them takes
  most of the time. Without the copy of the finished buffer that this benchmark makes,
  saving is 1.9× as fast with 2 MB, 1.2× with 11 MB, about equal with 18 MB and 1.1×
  with 54 MB (C++17).
- With Clang, one workload is clearly slower: saving `msg-static-version` at `-O2` takes
  46 ns instead of 36 ns.
- `rtree-file` gains most of its 15× because the baseline needs a seek and a write for
  every entry (section 10.4).
- Loading `strings` is not faster with the engine than in the C++17 build: 1.48 ms
  against 1.41 ms, although it executes fewer instructions (32 M against 37 M).
- Without reflection, 10 of the 17 loads without `rtree` execute 2% to 20% more
  instructions than they would with another return type: `pods-big-endian` 256 M
  instead of 214 M.
  Cista's generic functions return `void` in these builds (section 10.1), and GCC
  then leaves 29 instances of `deserialize` out of line in the C++17 benchmark. With
  an empty struct, as in reflection builds, it leaves 8. The stricter loading of
  section 8.1 is not the cause: none of them contains a `bitvec` or an `rtree`. The
  times above include this cost.
- Treat differences below about 10% as noise. Instruction counts are stable and are in
  `tools/bench/results-engine.txt`.

### 11.2 Compile time

One file that saves and loads 30 structs with 50 to 80 members each, at `-O2`:

| Build | CPU time | Peak memory | Compiler instructions | Code size |
|---|---:|---:|---:|---:|
| Baseline, C++17 | 30.9 s | 3,347 MB | 212.7 G | 184 kB |
| C++17 | 4.5 s | 396 MB | 35.5 G | 180 kB |
| C++26, binding packs | 4.5 s | 480 MB | 33.8 G | 155 kB |
| C++26, reflection engine | 3.8 s | 388 MB | 25.7 G | 58 kB |

A file that only computes the type hashes of these structs takes 1.1 s in C++17 and
2.2 s with the engine, against 8.8 s with the baseline. Including the header takes
about twice as long in C++26 (1.2 s) as in C++17 (0.6 s), mostly because of larger
standard headers. The same is true of the baseline.

### 11.3 Reproducing

`tools/bench/runtime.cc` holds the workloads. Compile it against the headers to
compare, then check the results with `tools/bench/compare.py`:

```sh
tmp=$(mktemp -d)
git archive 4d94489 include | tar x -C "$tmp"
g++-16 -std=c++17 -O2 -DNDEBUG -I"$tmp/include" tools/bench/runtime.cc -o "$tmp/baseline"
g++-16 -std=c++26 -freflection -O2 -DNDEBUG -Iinclude tools/bench/runtime.cc -o "$tmp/engine"
for x in baseline engine; do taskset -c 6 "$tmp/$x" --runs 3 > "$tmp/$x.txt"; done
python3 tools/bench/compare.py --baseline "$tmp/baseline.txt" "$tmp/engine.txt"
```

`compare.py` fails if output bytes differ, or if a workload executes over 5% more
instructions than the baseline. Counting them needs `perf_event_open`, which most
virtual machines do not offer. There, run every benchmark program through
`tools/bench/count_instructions.py`, which counts with callgrind; the CI job does so.
Or pass `--allow-missing-counts`: only the bytes are compared then.

`tools/bench/wide_structs.py` measures compile time. Its default is `-O0`, and
`--perf` needs the `perf` tool. The four rows of the table in section 11.2:

```sh
ws() { python3 tools/bench/wide_structs.py --cxx g++-16 --opt=-O2 --perf "$@"; }
ws --std c++17 --include "$tmp/include"  # baseline
ws --std c++17
ws --std c++26                           # binding packs
ws --std c++26 --flags=-freflection      # reflection engine
```

`--op type_hash` compiles only the type hashes, and `--op headers` only the header.

## 12. Tests

| Test | What it proves |
|---|---|
| `golden_test.cc`, `test/golden/` | About 100 types: every backend reproduces the hashes and bytes that an older version wrote (`1d45f71`, C++17, GCC), and loads them with all checks on. The baseline reproduces them, too, except for `bitvec` in big-endian buffers (section 8.1). Compilers other than GCC check only the buffers without a type hash, because some type hashes differ between compilers (section 13) |
| `cpp26_reflection_test.cc` | Types that only C++26 accepts, pinned hashes, annotations, analyses, layouts with shared bytes |
| `hook_detection_test.cc` | User overloads are recognised, also if they return exactly what Cista's function for the same type returns. Functions of a base class are not skipped |
| `container_model_test.cc` | Every container alias has a model and both type hashes; a new one fails until it is described |
| `crafted_buffer_test.cc` | Buffers with overlapping objects are rejected, and corrupted ones never cause an access outside the buffer |
| `loadable_types_test.cc` | One function for a type is enough to load it, also a `serialize` for one target or mode only. The value of a `strong` is converted, checked and freed, unless you have a function for the `strong` type. What to do for a target that Cista does not know |
| `rtree_test.cc` | Every tree that `insert` and `delete` leave behind can be loaded, and nothing of a deleted entry reaches a buffer. A node is saved with few writes, and holds the entries in use and zeros |
| `large_array_test.cc` | Large arrays do not exceed compiler limits |
| `cista-compile-fail-test` | 55 files that must fail with their expected message, among them every way to read a bit-field without reflection, and loading types that Cista cannot read |
| `cista-test-mixed-backends` | Two backends linked into one program |
| `cista-fuzz-replay` | All 8 fuzz targets with the engine, 5,000 mutations each, with address and undefined-behaviour sanitizers |
| `cista-test-ubsan` | Compile-time hashes still build with `-fsanitize=undefined` |

`cista-test` and `cista-test-single-header` run the test files in C++17, the same
names with `-26` run them in C++26. `.github/workflows/cpp26.yml` runs all of this with
GCC 16. Its benchmark job, built at `-O3`, fails if a workload executes over 5% more
instructions than `master`, or if the engine misses the targets in
`tools/bench/targets-engine.txt`.

To run the engine tests locally:

```sh
cmake -G Ninja -S . -B build -DCISTA_FMT=OFF -DCMAKE_CXX_COMPILER=g++-16 \
  -DCMAKE_BUILD_TYPE=Release -DCISTA_REFLECTION=ON
cmake --build build --target cista-test-26 cista-compile-fail-test
(cd build && ./cista-test-26)
```

The workflow file has the options of the other configurations.

Results of a local run on 2026-12-27, on Linux with GCC 16.2 unless noted. The code was
`6954641`:

| Configuration | Program | Passed |
|---|---|---|
| Engine, Release | `cista-test-26` | 419 of 419 |
| | `cista-test-single-header-26` | 419 of 419 |
| | `cista-test-mixed-backends` | yes |
| | `cista-compile-fail-test` | 55 of 55 |
| Engine, Debug, under valgrind | `cista-test-26` | 419 of 419, no errors or leaks |
| Engine, `CISTA_ENGINE_CONSERVATIVE` | `cista-test-26` | 419 of 419 |
| Engine, run-time type hashes | `cista-test-26` | 418 of 418 |
| Engine, Release, sanitizers | `cista-fuzz-replay` | 8 targets, 5,001 inputs each, no reports |
| Binding packs | `cista-test-26` | 372 of 372 |
| | `cista-test-single-header-26` | 372 of 372 |
| Legacy, C++26 | `cista-test-26` | 358 of 358 |
| Legacy, C++17 | `cista-test` | 356 of 356 |
| | `cista-test-single-header` | 356 of 356 |
| | `cista-test-ubsan` | 9 of 9 |
| Legacy, C++17, Clang 23 | `cista-test` | 356 of 356 |

The totals differ because some tests exist only for certain backends. The variants
(conservative, run-time hashes, single header with C++26, legacy C++26) and Clang were
built at `-O0`.

The tests write files with fixed names to the current directory. If several test
programs run at once, give each its own directory; otherwise the file tests can fail.

## 13. Known limits

- **Compilers.** The C++26 backends support GCC only. This work has not been tested
  with MSVC.
- **Specializations of Cista's functions.** The engine does not see them. One that
  returns `generic_tag<T>` compiles and is left out without a diagnostic (section 8.2).
- **Late `type_hash` overloads.** With GCC 12 or newer, an overload that is declared after
  the first use of `type_hash_v` for the type is ignored without a diagnostic
  (section 8.1).
- **Types with only a `serialize` of their own.** Loading checks nothing inside of them
  (section 3).
- **A `serialize` that loading does not find.** Loading does not find a `serialize` that
  exists only for a target of your own, or only for a mode that has nothing to do with
  the one for loading (section 10.1). If Cista cannot read the type, loading does not
  compile. For a `strong` type there is no diagnostic: its value is loaded like any
  other. If the function saves something else, the load can throw, and with `UNCHECKED`
  it can access memory outside the buffer. If the function returns `auto` and its body
  does not compile for the targets of Cista, loading does not compile, either. In all
  three cases, an empty `check_state` for the type is enough.
- **Big endian.** `SERIALIZE_BIG_ENDIAN` converts integers and `chrono` types, but not
  enums, floating-point numbers, alone or in a `strong`, or the number of bits in a
  class derived from `bitvec`. They keep the byte order of the machine that wrote the
  buffer. Buffers with such values are not portable between machines with different byte
  orders, and loading notices at most a number of bits that does not fit. The baseline
  has the same limit, also for `bitvec` itself.
- **Deleted entries of an `mm_rtree`** stay in its file until their place is used again
  or their whole node is freed, because its nodes are used directly in the file and are
  never saved. The baseline does not clear freed nodes, either.
- **Base classes with functions of their own, in C++26 without reflection.** A struct
  that inherits all its members from such a class of yours is read member by member,
  and the functions are not called (section 3). C++17 and the engine reject the
  struct.
- **Strict enums in unions** are not checked (section 4).
- **Loading without reflection** depends on what GCC inlines. The generic functions
  return `void` there, and at `-O2` this costs up to 20% more instructions than an
  empty struct as the return type would (section 11.1). Some of these loads are also
  slower at `-O3` than at `-O2`.
- **Fuzzing.** The engine cannot use libFuzzer, which needs Clang. The replay driver
  mutates a seed but does not search for new coverage.
- **Hashes across compilers.** The type hashes of enums, floats, `chrono` types and
  `strong` tags contain names spelled by the compiler. GCC 16 and Clang 23 spell most
  of them alike, and those hashes are equal. They differ for `long` as a template
  argument (`long int` with GCC) and for names in inline namespaces, such as the
  clocks of libstdc++. A `time_point`, or an enum nested in `holder<long>`, therefore
  has another hash, and its buffers are not portable between the two compilers with
  `WITH_VERSION`. The baseline has the same limit. The schema hash contains such
  names, too.

## 14. Source map

Paths are relative to `include/cista/`.

| File | Content |
|---|---|
| `reflection/backend.h` | Backend selection |
| `reflection/type_model.h` | Members, layout, names, annotations |
| `reflection/schema.h` | Schema hash, schema evolution, enum checks |
| `reflection/to_tuple.h` | Member access (generated by `tools/to_tuple_generator`) |
| `reflection/for_each_field.h` | Iteration without tuples |
| `reflection/printable.h`, `reflection/member_index.h` | Printing and the index of a member (section 5) |
| `engine/overload_tags.h` | Return types of Cista's own functions |
| `engine/overload_query.h` | Which function a call picks, and whether there is any for a type |
| `engine/container_model.h` | One description per container |
| `engine/save_analysis.h` | What saving may skip, type-graph search, error messages |
| `engine/load_analysis.h` | What loading may skip |
| `engine/padding.h` | Padding of `cista_members()` types |
| `engine/byte_range.h` | A range of bytes in an object |
| `type_hash/type_hash.h` | Hash rules, evaluation at compile time and run time |
| `type_hash/hashed_members.h` | The member list shared by both type hashes |
| `type_hash/static_type_hash.h` | The static type hash |
| `equal_to.h`, `hashing.h` | Comparing and hashing values, bitwise equality |
| `mode.h` | The modes, `WITH_SCHEMA_HASH` and `ZERO_PADDING` included |
| `targets/buf.h` | Writing to a buffer |
| `serialization.h` | Public functions, contexts, and the code that runs |
| `attributes.h` | `CISTA_COLD` and `CISTA_FLATTEN` |

Outside of it: `tools/to_tuple_generator` generates `to_tuple.h`, `tools/bench` has the
benchmarks, and `tools/fuzz/replay_main.cc` is the replay driver of the fuzz targets.

## 15. Background

Why the implementation looks the way it does. You do not need this section to use Cista.

### 15.1 Parts of C++26 in use

| Paper | Content | Used for |
|---|---|---|
| [P2996](https://wg21.link/P2996) | Reflection: `^^`, `[: :]`, `<meta>` | the type model |
| [P1306](https://wg21.link/P1306) | Expansion statements: `template for` | loops over members |
| [P3394](https://wg21.link/P3394) | Annotations: `[[=value]]` | section 4 |
| [P3293](https://wg21.link/P3293) | Splicing a base class | base classes of `reflect` types |
| [P3491](https://wg21.link/P3491) | `define_static_string` | names and messages |
| [P2741](https://wg21.link/P2741) | Computed `static_assert` messages | errors with a member path |
| [P1061](https://wg21.link/P1061) | Structured bindings that introduce a pack | the binding-pack backend |

C++26 cannot generate functions. `define_aggregate` generates types only, and schema
evolution uses it for old layouts.

### 15.2 Why not simply list the members

Replacing the C++17 ladder by a loop over `nonstatic_data_members_of` looks sufficient, but
changes what existing types mean:

- Members of base classes are lost without an error, both next to members of the derived
  class and in `struct d : b {}`.
- `std::array` becomes a struct with one member, and a C array is no class at all.
- Structs with anonymous members are accepted, although no other build can read them.

Hence the classification of section 9.2. Listing members also makes nothing faster at
run time: the optimizer already turned the run-time member offsets of C++17 into
constants. It helps the compiler only, because the tuples of the C++17 implementation
were what made wide structs expensive to compile. The speed at run time comes from the
analyses.

### 15.3 What needs reflection

| Technique | Needs reflection |
|---|---|
| Direct loops over members, verbatim analysis | not in principle: a pack has the member types, but no private members and no bases with data |
| Pointer elision | in practice: it searches a type graph that can have cycles, which is hard to write with templates |
| Padding and bitwise equality at compile time | yes: the offsets of members are not constants otherwise |
| Names, annotations, private members, bases with data | yes |
| Type hash as a constant | no: it needs GCC 12 or newer, in any language mode (section 9.4) |
| Detection of `type_hash` overloads and of types that nothing can load | no: every build has it |

The analyses exist with reflection only, because a GCC that has binding packs has
reflection, too.

### 15.4 Decisions

| Decision | Reason |
|---|---|
| Keep the binding packs | GCC's reflection is new. If it fails, `CISTA_NO_REFLECTION` still compiles wide structs quickly |
| Keep the C++17 ladder at 128 members | A higher limit makes a larger header for everyone; C++26 builds have no limit |
| Accept more than 128 members, empty bases and C arrays without annotation | Their meaning is obvious and no member is left out. `CISTA_PORTABLE` rejects them |
| Require `reflect` for bases with data, private members and bit-fields | There is a real choice, or a risk of losing data |
| No macro that hides annotations from other compilers | Two builds would read the same type differently. For the same reason, `cista::attr` exists in reflection builds only: GCC in C++17 mode ignores unknown annotations with a warning |
| `ZERO_PADDING` is a mode, not the default | It takes an extra pass over the elements of a container |
| The schema hash is separate from the type hash and covers names | Existing buffers stay valid. A rename is noticed on purpose |
| `CISTA_PRINTABLE` prints no names | Its output must not depend on the build |
| `buf::write(pos, value)` still checks bounds | Leaving the check out would change the interface that user-written targets implement |
| `cista_member_offset` still uses `offsetof` | It also names nested members (`h_.ptr_`), which a reflection cannot. Constant offsets from reflection are not faster |

### 15.5 Risks

- **One compiler.** Only GCC runs the engine, so a bug in GCC cannot be cross-checked with
  a second one. The golden files, written by a C++17 build, would show wrong output.
  `CISTA_NO_REFLECTION` is the way out.
- **A wrong analysis** would skip necessary work. Three things guard against it: unknown
  types are never skipped, `CISTA_ENGINE_CONSERVATIVE` must give the same bytes, and a
  container without a model fails a test.
- **New wire format.** The hashes of the types that only C++26 builds accept cannot
  change any more once a release has written them. Tests pin them.
- **Mixed builds** rely on both versions of a function writing the same bytes
  (section 8.3).
