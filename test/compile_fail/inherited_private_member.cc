// EXPECT: inherits the member
// An aggregate does not open the private members of its base class.
#include "cista/serialization.h"
class handle {
  int secret_{42};
  char const* name_{"name"};
};
struct derived : handle {};
struct holder {
  derived d_;
  int x_;
};
void go(holder& h) { cista::serialize(h); }
