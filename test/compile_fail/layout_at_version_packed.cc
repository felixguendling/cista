// EXPECT: the layout of an older version of this type cannot be generated
// define_aggregate cannot generate packed types.
#include "cista/serialization.h"
struct __attribute__((packed)) s {
  char a;
  int b;
  [[= cista::attr::since{2}]] int c;
};
int main() { return sizeof(cista::layout_at_version_t<s, 1>); }
