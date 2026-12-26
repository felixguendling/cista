// EXPECT: attempt to take address of bit-field
// FLAGS: no-reflection
// A const& would bind to a temporary copy of the bit-field.
#include "cista/serialization.h"
struct s {
  int a : 3;
  int b;
};
void go(s const& v) { cista::serialize(v); }
