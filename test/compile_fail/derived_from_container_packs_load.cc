// EXPECT: the type inherits its members from a container
// FLAGS: no-reflection
#include "cista/serialization.h"
struct maybe : cista::optional<int> {};
struct holder {
  maybe m_;
};
void go(cista::byte_buf& b) { cista::deserialize<holder>(b); }
