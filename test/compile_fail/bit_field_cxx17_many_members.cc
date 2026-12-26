// EXPECT: cannot bind bit-field
// FLAGS: no-reflection
// A const& would bind to a temporary copy of the bit-field.
#define CISTA_NO_BINDING_PACKS
#include "cista/hashing.h"
struct s {
  int a : 3;
  int b;
  int m02, m03, m04, m05, m06, m07, m08, m09, m10, m11, m12, m13, m14, m15;
  int m16, m17, m18;
};
auto go(s const& v) { return cista::hashing<s>{}(v); }
