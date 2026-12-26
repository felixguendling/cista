// EXPECT: points inherits its members from cista::basic_vector<int
// The generic functions would save the pointer and the size of the vector as
// plain members, and never call the functions of the vector.
#include "cista/serialization.h"
struct points : cista::offset::vector<int> {};
struct holder {
  points p_;
};
void go(holder& h) { cista::serialize(h); }
