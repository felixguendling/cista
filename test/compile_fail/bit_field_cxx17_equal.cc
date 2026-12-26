// EXPECT: cannot bind bit-field
// FLAGS: no-reflection
// A const& would bind to a temporary copy of the bit-field.
#define CISTA_NO_BINDING_PACKS
#include "cista/equal_to.h"
struct s {
  int a : 3;
  int b;
};
bool go(s const& a, s const& b) { return cista::equal_to<s>{}(a, b); }
