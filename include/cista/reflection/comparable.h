#pragma once

#include "cista/reflection/for_each_field.h"

#define CISTA_COMPARABLE()                             \
  template <typename T>                                \
  bool operator==(T&& b) const {                       \
    return cista::detail::comparable_members(*this) == \
           cista::detail::comparable_members(b);       \
  }                                                    \
                                                       \
  template <typename T>                                \
  bool operator!=(T&& b) const {                       \
    return cista::detail::comparable_members(*this) != \
           cista::detail::comparable_members(b);       \
  }                                                    \
                                                       \
  template <typename T>                                \
  bool operator<(T&& b) const {                        \
    return cista::detail::comparable_members(*this) <  \
           cista::detail::comparable_members(b);       \
  }                                                    \
                                                       \
  template <typename T>                                \
  bool operator<=(T&& b) const {                       \
    return cista::detail::comparable_members(*this) <= \
           cista::detail::comparable_members(b);       \
  }                                                    \
                                                       \
  template <typename T>                                \
  bool operator>(T&& b) const {                        \
    return cista::detail::comparable_members(*this) >  \
           cista::detail::comparable_members(b);       \
  }                                                    \
                                                       \
  template <typename T>                                \
  bool operator>=(T&& b) const {                       \
    return cista::detail::comparable_members(*this) >= \
           cista::detail::comparable_members(b);       \
  }

#define CISTA_FRIEND_COMPARABLE(class_name)                          \
  friend bool operator==(class_name const& a, class_name const& b) { \
    return cista::detail::comparable_members(a) ==                   \
           cista::detail::comparable_members(b);                     \
  }                                                                  \
                                                                     \
  friend bool operator!=(class_name const& a, class_name const& b) { \
    return cista::detail::comparable_members(a) !=                   \
           cista::detail::comparable_members(b);                     \
  }                                                                  \
                                                                     \
  friend bool operator<(class_name const& a, class_name const& b) {  \
    return cista::detail::comparable_members(a) <                    \
           cista::detail::comparable_members(b);                     \
  }                                                                  \
                                                                     \
  friend bool operator<=(class_name const& a, class_name const& b) { \
    return cista::detail::comparable_members(a) <=                   \
           cista::detail::comparable_members(b);                     \
  }                                                                  \
                                                                     \
  friend bool operator>(class_name const& a, class_name const& b) {  \
    return cista::detail::comparable_members(a) >                    \
           cista::detail::comparable_members(b);                     \
  }                                                                  \
                                                                     \
  friend bool operator>=(class_name const& a, class_name const& b) { \
    return cista::detail::comparable_members(a) >=                   \
           cista::detail::comparable_members(b);                     \
  }
