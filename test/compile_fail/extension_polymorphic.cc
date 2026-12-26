// EXPECT: is polymorphic
#include "cista/serialization.h"
struct[[= cista::attr::reflect]] s {
  virtual ~s() = default;
  int a;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
