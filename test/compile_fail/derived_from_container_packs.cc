// EXPECT: the type inherits its members from a container
// FLAGS: no-reflection
// A binding pack names the members of the vector, too.
#include "cista/serialization.h"
struct points : cista::offset::vector<int> {};
struct holder {
  points p_;
};
void go(holder& h) { cista::serialize(h); }
