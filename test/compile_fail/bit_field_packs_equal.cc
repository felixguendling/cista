// EXPECT: attempt to take address of bit-field
// FLAGS: no-reflection
// A const& would bind to a temporary copy of the bit-field.
#include "cista/equal_to.h"
struct s {
  int a : 3;
  int b;
};
bool go(s const& a, s const& b) { return cista::equal_to<s>{}(a, b); }
