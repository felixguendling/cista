// EXPECT: is a reference
#include "cista/serialization.h"
int g = 0;
struct[[= cista::attr::reflect]] s {
  int& r = g;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
