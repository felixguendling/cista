// EXPECT: CISTA_PORTABLE: the C++17 backend cannot read this type
#define CISTA_PORTABLE
#include "cista/serialization.h"
struct base {
  int x;
};
struct[[= cista::attr::reflect]] s : base {
  int a;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
