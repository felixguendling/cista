// EXPECT: holds a pointer or a container
// The address is hidden in an array of unions.
#include "cista/serialization.h"
struct[[= cista::attr::reflect]] s {
  union {
    long i;
    int* p;
  } u[2];
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
