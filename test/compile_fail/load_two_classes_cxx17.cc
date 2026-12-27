// EXPECT: cista: the type cannot be loaded, because its members cannot be read
// FLAGS: no-reflection
#define CISTA_NO_BINDING_PACKS
#include "cista/serialization.h"
struct base {
  int x_;
};
struct two : base {
  cista::offset::string s_;
};
struct root {
  int a_;
  two t_;
};
void go(cista::byte_buf& b) { cista::deserialize<root>(b); }
