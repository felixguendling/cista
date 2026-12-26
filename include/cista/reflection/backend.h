#pragma once

// Selects how Cista reads the members of a type.
//
//   CISTA_HAS_REFLECTION     C++26 static reflection (P2996) together with
//                            expansion statements (P1306): the reflection
//                            engine, the primary backend. GCC >= 16 with
//                            -std=c++26 -freflection.
//   CISTA_HAS_BINDING_PACKS  C++26 structured bindings that introduce a pack
//                            (P1061): the fallback when reflection is off.
//   neither                  the C++17 legacy backend (arity probe and the
//                            generated structured-binding ladder).
//
// Escape hatches (also used by CI to test every backend on one compiler):
//   CISTA_NO_REFLECTION      never use reflection
//   CISTA_NO_BINDING_PACKS   never use binding packs
//
// Testing switch: CISTA_ENGINE_CONSERVATIVE makes every analysis of the
// reflection engine give its safe answer (nothing is verbatim, every pointer
// may be reachable, every object is bounds-checked). The output must not
// change.
//
// Note: __has_include(<meta>) is true on GCC 16 even in C++17 mode, so it
// cannot be used for detection.

#if defined(__has_include)
#if __has_include(<version>)
#include <version>
#endif
#endif

#if !defined(CISTA_HAS_REFLECTION)
#if !defined(CISTA_NO_REFLECTION) && !defined(__CUDACC__) &&                 \
    defined(__cpp_impl_reflection) && defined(__cpp_expansion_statements) && \
    defined(__cplusplus) && __cplusplus > 202302L
#include <meta>
#if defined(__cpp_lib_reflection)
#define CISTA_HAS_REFLECTION 1
#endif
#endif
#endif
#if !defined(CISTA_HAS_REFLECTION)
#define CISTA_HAS_REFLECTION 0
#endif

// Binding packs are used on GCC in C++26 mode only: Clang also offers them
// as an extension in older modes, and the C++26 backends target GCC for
// now. Define CISTA_HAS_BINDING_PACKS=1 to force them.
#if !defined(CISTA_HAS_BINDING_PACKS)
#if !defined(CISTA_NO_BINDING_PACKS) && defined(__GNUC__) &&                \
    !defined(__clang__) && defined(__cplusplus) && __cplusplus > 202302L && \
    defined(__cpp_structured_bindings) && __cpp_structured_bindings >= 202411L
#define CISTA_HAS_BINDING_PACKS 1
#else
#define CISTA_HAS_BINDING_PACKS 0
#endif
#endif

#if defined(CISTA_ENGINE_CONSERVATIVE)
#if !defined(CISTA_NO_VERBATIM)
#define CISTA_NO_VERBATIM
#endif
#if !defined(CISTA_NO_PTR_ELISION)
#define CISTA_NO_PTR_ELISION
#endif
#if !defined(CISTA_NO_CHECK_ELISION)
#define CISTA_NO_CHECK_ELISION
#endif
#endif

// The backend that reads plain aggregates.
#define CISTA_BACKEND_LEGACY 0
#define CISTA_BACKEND_PACKS 1
#define CISTA_BACKEND_REFLECTION 2

#if CISTA_HAS_REFLECTION
#define CISTA_BACKEND CISTA_BACKEND_REFLECTION
#elif CISTA_HAS_BINDING_PACKS
#define CISTA_BACKEND CISTA_BACKEND_PACKS
#else
#define CISTA_BACKEND CISTA_BACKEND_LEGACY
#endif

namespace cista {

enum class reflection_backend { legacy, packs, reflection };

inline constexpr auto const active_reflection_backend =
#if CISTA_HAS_REFLECTION
    reflection_backend::reflection;
#elif CISTA_HAS_BINDING_PACKS
    reflection_backend::packs;
#else
    reflection_backend::legacy;
#endif

}  // namespace cista
