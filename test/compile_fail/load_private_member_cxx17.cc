// EXPECT: cista: the type cannot be loaded, because its members cannot be read; implement cista_members() or deserialize() for it, or an empty check_state() if loading has nothing to do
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
