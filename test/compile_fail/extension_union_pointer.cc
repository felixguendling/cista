// EXPECT: holds a pointer or a container
#include "cista/serialization.h"
struct[[= cista::attr::reflect]] s {
  union {
    int i;
    int* p;
  };
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
