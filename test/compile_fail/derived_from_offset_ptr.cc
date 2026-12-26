// EXPECT: int_ptr inherits its members from cista::offset_ptr<int
// The offset would be saved as a number: it is only right where the object is.
#include "cista/serialization.h"
struct int_ptr : cista::offset_ptr<int> {};
struct holder {
  int_ptr l_;
};
void go(holder& h) { cista::serialize(h); }
