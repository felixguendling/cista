// EXPECT: attempt to take address of bit-field
// FLAGS: no-reflection
// The object is not const, but the bit-field is.
#include "cista/reflection/for_each_field.h"
struct s {
  int const a : 3;
  int b;
};
void go(s& v) {
  cista::for_each_field(v, [](auto const&) {});
}
