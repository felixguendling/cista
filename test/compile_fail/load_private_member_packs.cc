// EXPECT: cista: the type cannot be loaded, because its members cannot be read
// FLAGS: no-reflection
#include "cista/serialization.h"
class secret {
  cista::offset::string s_;
};
struct root {
  cista::offset::vector<secret> v_;
};
void go(cista::byte_buf& b) { cista::deserialize<root>(b); }
