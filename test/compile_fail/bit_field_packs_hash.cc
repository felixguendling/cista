// EXPECT: attempt to take address of bit-field
// FLAGS: no-reflection
// A const& would bind to a temporary copy of the bit-field.
#include "cista/hashing.h"
struct s {
  int a : 3;
  int b;
};
auto go(s const& v) { return cista::hashing<s>{}(v); }
