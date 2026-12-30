#pragma once

#if defined(CISTA_NO_FORCE_INLINE)
#define CISTA_FORCE_INLINE inline
#define CISTA_LAMBDA_INLINE
#elif defined(_MSC_VER) && !defined(__clang__)
#define CISTA_FORCE_INLINE __forceinline
#define CISTA_LAMBDA_INLINE
#elif defined(__GNUC__) || defined(__clang__)
#define CISTA_FORCE_INLINE inline __attribute__((always_inline))
#define CISTA_LAMBDA_INLINE __attribute__((always_inline))
#else
#define CISTA_FORCE_INLINE inline
#define CISTA_LAMBDA_INLINE
#endif
