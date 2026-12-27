// EXPECT: cannot be read; implement cista_members() or deserialize() for it
// FLAGS: no-reflection
#define CISTA_NO_BINDING_PACKS
#include "cista/serialization.h"
class secret {
  cista::offset::string s_;
};
struct root {
  cista::offset::vector<secret> v_;
};
void go(cista::byte_buf& b) { cista::deserialize<root>(b); }
