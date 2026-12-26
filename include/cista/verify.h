#pragma once

#include <stdexcept>
#include <string>

#include "cista/attributes.h"
#include "cista/cista_exception.h"
#include "cista/exception.h"

namespace cista {

namespace detail {

[[noreturn]] CISTA_COLD inline void throw_verify_failed(char const* msg) {
  throw_exception(cista_exception{msg});
}

}  // namespace detail

inline void verify(bool const condition, char const* msg) {
  if (!condition) {
    detail::throw_verify_failed(msg);
  }
}

inline void verify_str(bool const condition, std::string msg) {
  if (!condition) {
    throw_exception(cista_exception{std::move(msg)});
  }
}

}  // namespace cista
