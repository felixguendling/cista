// EXPECT: attempt to take address of bit-field
// FLAGS: no-reflection
// The hash would not contain the width of the bit-field.
#include "cista/type_hash/type_hash.h"
struct s {
  int a : 3;
  int b;
};
auto go() { return cista::type_hash<s>(); }
