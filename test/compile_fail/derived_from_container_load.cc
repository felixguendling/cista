// EXPECT: points inherits its members from cista::basic_vector<int
// Nothing would check the size of the vector.
#include "cista/serialization.h"
struct points : cista::offset::vector<int> {};
struct holder {
  points p_;
};
void go(cista::byte_buf& b) { cista::deserialize<holder>(b); }
