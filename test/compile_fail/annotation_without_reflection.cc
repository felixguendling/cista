// EXPECT: cista::attr
// FLAGS: no-reflection
// Annotation types only exist with reflection: a build without it must fail
// instead of silently reading the type differently.
#include "cista/serialization.h"
struct[[= cista::attr::reflect]] s {
  int a;
};
int main() {}
