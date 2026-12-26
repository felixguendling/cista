// EXPECT: holds a pointer or a container
// The address is hidden in an array of pointers.
#include "cista/serialization.h"
struct[[= cista::attr::reflect]] s {
  union {
    long i;
    int* p[2];
  } u;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
