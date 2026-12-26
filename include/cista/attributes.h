#pragma once

// Hints that keep the hot paths independent of the inlining heuristics of the
// compiler, which change with unrelated code in the same file.
//
//   CISTA_COLD     for functions that only throw: they stay out of line. A
//                  check then costs its caller a comparison and a call that is
//                  never reached, and small checking functions get inlined.
//   CISTA_FLATTEN  inlines everything that the function calls.
#if defined(__GNUC__) || defined(__clang__)
#define CISTA_COLD [[gnu::cold, gnu::noinline]]
#define CISTA_FLATTEN [[gnu::flatten]]
#elif defined(_MSC_VER)
#define CISTA_COLD __declspec(noinline)
#define CISTA_FLATTEN
#else
#define CISTA_COLD
#define CISTA_FLATTEN
#endif
