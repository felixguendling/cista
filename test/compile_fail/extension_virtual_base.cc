// EXPECT: virtual base class
#include "cista/serialization.h"
struct base {
  int x;
};
struct[[= cista::attr::reflect]] s : virtual base {
  int a;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
