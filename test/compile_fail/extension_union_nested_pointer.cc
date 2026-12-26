// EXPECT: holds a pointer or a container
// The address is hidden in a pointer in a base class of a struct in a nested
// union.
#include "cista/serialization.h"
struct base {
  int* p;
};
struct derived : base {
  int i;
};
struct[[= cista::attr::reflect]] s {
  union {
    long i;
    union {
      char c;
      derived d;
    } n;
  } u;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
